# world-context.md — 编辑器并行预热两份关卡时的服务替换与对象归属

**分析对象**：本仓库 `src/entt` 中的 `entt::locator`、`entt::resource_cache`、`entt::resource`
以及它们底层的 `entt::dense_map`。`testbed/` 本身没有使用 `locator`/`resource`（全目录 0 处引用），
所以下面的结论是对“编辑器若用这两个原语搭资源服务”这一场景的库级分析，引用均为实际代码行。

---

## 0. 结论摘要

1. `entt::locator<Service>` 对**每个 Service 类型只有一个进程级槽位**
   （`inline static stl::shared_ptr<Service> service`，`src/entt/locator/locator.hpp:156`）。
   它不是 `thread_local`，也不是“每关卡一份”。
   因此“两个关卡各 emplace 自己的同种服务”实际上是**对同一个槽位互相覆盖**。
2. `entt::resource_cache` 是**值语义的实例**（内部一张 `dense_map<id_type, shared_ptr<...>>`，
   `src/entt/resource/cache.hpp:129-130,381`）。两个关卡各自构造的 cache 天然相互隔离，
   一次 `force_load` 只影响被操作的 cache 以及从它提前取出的旧 handle。
3. **工作线程本身不提供隔离**：`thread_local` 在整个仓库出现 0 次；线程不改变静态存储期。
   隔离只能来自“每个关卡各自持有独立对象”（独立 cache / 独立 registry），与线程无关。
4. 替换后**会看到新对象**的只有：替换完成并且之后重新查询槽位/索引的读者。
   **仍持有原对象**的是：替换前导出的 `locator::handle()`，或替换前取出的 `resource<T>` handle
   （shared_ptr 保活）。只持有 `value()` 返回的 `Service&` 的读者**两者都不是**——
   原对象被销毁后该引用悬垂（若另有 handle 保活，则引用指向旧对象、陈旧但有效）。
5. 关卡结束后对象归属看“谁持有 shared_ptr”：cache 的条目随 cache 销毁而释放，
   但 handle 会把对象生命延长到最后一个 owner；locator 槽位是进程级的，**不随关卡结束**，
   必须显式 `reset()`，否则预览/下一关会解析到上一关的服务。

---

## 1. 代码里“资源服务”实际是什么

### 1.1 `locator`：每个 `Service` 类型一个进程级槽位

`locator.hpp` 的存储就是一行类内静态变量：

```cpp
// src/entt/locator/locator.hpp:153-156
private:
    // stl::shared_ptr because of its type erased allocator which is useful here
    inline static stl::shared_ptr<Service> service{};
```

`stl::shared_ptr` 就是 `std::shared_ptr`（`src/entt/stl/memory.hpp:26`）。
`inline static` 成员属于类模板的静态存储期数据：同一程序内、同一 `Service` 类型的所有线程
共享同一个 `shared_ptr` 对象（连同它指向的对象）。仓库中没有任何 `thread_local`
（`grep -rn thread_local src single_include test testbed docs` 结果为 0）。

对外的写入口全部是对这个槽位**整体重新赋值**：

| 操作 | 代码 | 语义 |
|---|---|---|
| `emplace<T>(args...)` | `locator.hpp:103-106` | `service = make_shared<T>(...)`，旧 `shared_ptr` 失去槽位这一份引用 |
| `emplace(allocator_arg, alloc, args...)` | `locator.hpp:118-121` | 同上，用 allocator 构造 |
| `reset()` / `reset(handle)` | `locator.hpp:137-139` | 把槽位换成空 / 换成 handle 里的指针 |
| `reset(ptr, deleter)` | `locator.hpp:148-151` | 槽位接管外部指针（自定义删除器） |

读入口：

| 操作 | 代码 | 返回 |
|---|---|---|
| `value()` | `locator.hpp:72-75` | 当前槽位对象的 `Service&`（裸引用，断言仅在 debug 生效） |
| `value_or<T>(args...)` | `locator.hpp:90-92` | 有则返回 `Service&`；没有才 `emplace` 兜底 |
| `handle()` | `locator.hpp:127-131` | 拷贝当前槽位的 `shared_ptr`（`node_type`），可跨替换保活旧对象 |

头文件注释明确写了使用约束（`locator.hpp:20-23`）：

> Users shouldn't retain references to a service. The recommended way is to
> retrieve the service implementation currently set each and every time the
> need for it arises.

文档也写明了 handle 的语义（`docs/md/locator.md:76-82`）：

> Note that exporting a service allows users to _share_ the object currently set
> in a locator. Replacing it will not replace the element, even where a service
> has been configured with a handle to the previous item.

**推论：`locator` 不是“权限/作用域”容器，只是“当前指针”。两次 emplace 同类型服务，
第二次就是替换第一次；槽位最终指向谁取决于最后一次写。**

### 1.2 `resource_cache`：值语义的实例

```cpp
// src/entt/resource/cache.hpp:129-130
using container_allocator = alloc_traits::template rebind_alloc<stl::pair<const id_type, typename Loader::result_type>>;
using container_type = dense_map<id_type, typename Loader::result_type, stl::identity, stl::equal_to<>, container_allocator>;
// ...
// src/entt/resource/cache.hpp:380-381
private:
    compressed_pair<container_type, loader_type> pool;
```

- 每个 `resource_cache` 对象**自己拥有一张 map**，键是 `id_type`，值是 loader 返回的
  `shared_ptr<Resource>`（默认 loader 为 `resource_loader<Type>`，`src/entt/resource/loader.hpp`）。
- 拷贝构造是默认的（`cache.hpp:166`）：拷贝出来的 cache 有**独立的 map**，
  但两边条目里的 `shared_ptr` 指向同一批资源对象——条目替换互不影响，资源内容则是共享的。
- `load(id, args...)`（`cache.hpp:289-295`）：已存在就原样返回，**根本不会调用 loader**；
  不存在才 `emplace`。
- `force_load(id, args...)`（`cache.hpp:302-304`）：永远先调用 loader，再
  `insert_or_assign`。对已存在的 key，落到底层是

  ```cpp
  // src/entt/container/dense_map.hpp:281-287
  if(auto it = constrained_find(key, index); it != end()) {
      it->second = stl::forward<Arg>(value);   // 旧 shared_ptr 在这里被覆盖
      return stl::make_pair(it, false);
  }
  ```

  即：**map 中那一个条目换成新对象；旧对象只有在别处还有 shared_ptr 时才继续存活。**
- `operator[]`（`cache.hpp:316-331`）和迭代器返回的是 `resource<T>` handle
  （`cache.hpp:27-118`），不是 `T&`。handle 内部是 `shared_ptr<T>`
  （`src/entt/resource/resource.hpp:31`），`operator*`/`operator->` 直接解引用它
  （`resource.hpp:138-153`）。

`resource<T>` 的定位（`resource.hpp:12-18`）：

> A handle wraps a resource and extends its lifetime. It also shares the same
> resource with all other handles constructed from the same element.
> As a rule of thumb, resources should never be copied nor moved.

---

## 2. 一次替换：谁看到新对象，谁仍持有原对象

设：关卡 A、关卡 B 并行预热，编辑器预览线程使用“默认服务”；现在对“同一种服务”做一次替换
（A、B 使用相同 `Service` 类型 / 相同 `Resource` 类型）。

### 2.1 如果服务放进 `entt::locator<Service>`

A 执行 `locator<Service>::emplace<LevelA>(...)`，B 执行 `emplace<LevelB>(...)`。
两者写的是**同一个 `inline static` 槽位**：

| 读者 | 看到什么 | 原因（代码） |
|---|---|---|
| 替换**之后**重新调用 `value()` / `value_or()` 的线程（且有 happens-before） | **新对象** | `locator.hpp:72-75,90-92` 每次都从槽位取 |
| 替换前通过 `handle()` 导出过 `node_type` 的读者 | **旧对象**，且不会被替换 | `handle()` 拷贝了 `shared_ptr`（`locator.hpp:127-131`）；文档 `locator.md:76-82` 明说替换不传播 |
| 替换前持有 `Service&`/`Service*`（来自 `value()`/`value_or()`）且**没有其他 owner** | **既不是新对象也不是可用旧对象**：悬垂引用/指针 | 槽位重新赋值后旧 `shared_ptr` 计数归零，对象被销毁；`value()` 返回的是裸引用 |
| 替换前持有 `Service&`，但别处有 handle 保活 | **旧对象**（陈旧但有效） | 对象未销毁，引用仍指向它 |
| 编辑器预览若只在启动时 `value_or<Default>()` 存了引用 | 替换后**悬垂**；若每帧重新 `value_or`，则**看到关卡服务**（被污染） | `value_or` 返回引用而非 handle（`locator.hpp:90-92`） |
| 未同步、与 `emplace` 并发的 `value()` | **未定义行为** | 对同一个 `shared_ptr` 对象的并发读/写是数据竞争；可能破坏引用计数、双重释放 |

关键点：**“两关各一份同种服务”在 locator 里不可能成立**。谁最后写，槽位就是谁的；
并行预热时最终归属不确定（甚至因数据竞争直接崩溃）。

### 2.2 如果服务是每关卡一个 `entt::resource_cache<Resource>`

A、B 各自构造 cache；在 A 上对同一个 id 做 `force_load`：

| 读者 | 看到什么 | 原因（代码） |
|---|---|---|
| A 上替换后重新 `cache[id]` / 遍历 / `load` 的读者 | **新对象** | `cache.hpp:302-304` + `dense_map.hpp:281-287` |
| A 上替换前取出的 `resource<T>` handle | **旧对象**，且被 handle 保活 | `resource.hpp:31,138-153`；`force_load` 只覆盖 map 条目 |
| B 的所有读者（B 是独立 cache） | **B 自己的对象**，完全看不到 A 的替换 | 每实例独立 map（`cache.hpp:381`） |
| 从 A 拷贝出来的 cache 副本的读者 | 若替换发生在拷贝**之后**，副本仍是旧对象；拷贝之后两者条目独立 | 默认拷贝构造复制 map（`cache.hpp:166`），条目内的 shared_ptr 只共享对象、不共享“映射关系” |
| 持有指向 map 元素的迭代器/引用的读者 | 替换/插入/`erase` 后**不保证有效** | `erase` 走 `move_and_pop`（`dense_map.hpp:296-305,664-675`）；插入可能触发 `rehash_if_required`（`307-310`） |
| 任何跨线程同时读写**同一个** cache 的读者 | **未定义行为** | cache/dense_map 无锁（见 §4） |

这正是“同一资源类型、两次替换”下两种归属的分界：
**同一 cache 实例内的读者按“查询时刻”分配新旧；handle 钉住旧对象；另一个实例永远不受影响。**

### 2.3 对照实验（已实际编译运行）

用一个最小程序验证（`entt` 头文件直接编译，`-std=c++20`），结果：

```
# locator: emplace 产生新对象，地址不同
ref addr 0x...c58, current addr 0x...aa8, same=0

# 用 cache 做替换
2. live after load=1
   after force_load: cache='v2' held='v1' live=2        # 旧对象被 handle 保活
   after erase: live=1 (held still 'v1')               # cache 不再拥有，handle 仍拥有
   scope end, live=0                                    # 最后一个 handle 释放

3. a='v2' b='v1' (b still old object)                   # cache 副本互不影响条目

4. orphan='kept' live=1                                 # handle 比 cache 活得久
   after reset live=0
```

注意：不要像实验早期那样在替换后解引用旧 `Service&`，那是悬垂访问（UB），
不能拿来“读到旧值”当作语义证据。

---

## 3. 工作线程本身是否提供隔离？

**不提供。** 三个层面：

1. **存储期**：`locator` 的槽位是 `inline static`（`locator.hpp:156`），静态存储期由整个程序共享；
   起一个 `std::thread` 不会得到新的槽位。仓库里没有 `thread_local`（0 处）。
2. **宏也不管这件事**：`ENTT_USE_ATOMIC` 只把少数内部静态计数换成原子
   （`src/entt/config/config.h:33-38`；用于 `monostate.hpp:47`、`family.hpp:19`、
   `type_info.hpp:19` 的 id 生成）。它**不**把 `locator` 的 `shared_ptr` 槽位变成原子，
   也**不**给 `resource_cache`/`dense_map` 加锁。
   `docs/md/config.md:53-60` 的原话是“`EnTT` 不提供多线程原语，用户自己决定同步点”。
3. **共享对象同样没有隔离**：即便把 cache 的引用传给工作线程，同一个 cache 实例仍只有一份 map；
   线程只是执行上下文，不是数据作用域。

因此，编辑器的“每关一份”必须落实为**每关一个独立对象**：

- 每关一个 `entt::resource_cache` 实例（最直接）；
- 或每关一个 `entt::registry`，服务放进 `registry.ctx()`（每 registry 独立的
  `dense_map<id_type, basic_any>`，`src/entt/entity/registry.hpp:132-200,1163-1175`）；
- 或者把关卡服务作为关卡对象的成员显式传参/传 handle，不经过 `locator`。

隔离来自“对象不同”，与线程数量无关；反过来，单线程里两个独立 cache 也一样隔离。

---

## 4. 并发读写的前提

### 4.1 `locator`

- **必须外部串行化**：`emplace`/`reset`/`value`/`handle` 对同一个静态槽位没有内部同步。
  一个线程写槽位、另一个线程读/拷槽位，是对同一个 `shared_ptr` 对象的数据竞争，直接 UB。
- **需要 happens-before**：即使没有数据竞争，读者也只有在锁/join/原子发布之后才能保证看见新指针。
- **不能跨替换保留 `Service&`**：引用不持有所有权；替换可能立刻销毁旧对象。
  若确实要在替换后继续使用旧对象，唯一受支持的手段是 `handle()` 导出的 `shared_ptr`。
- **不能靠 `ENTT_USE_ATOMIC` 解决**：见 §3。
- 结论：**并行预热不能写同一个 locator 槽位**。要么把 locator 的写收拢到主线程/关卡结束后的
  串行点；要么不要在热路径上使用 locator。

### 4.2 `resource_cache`

- **同一 cache 实例**：读写都必须外部加锁。`load`/`force_load`/`erase`/`clear` 会修改 map；
  `operator[]`、`begin()/end()`、`contains` 会遍历 map。cache 与 dense_map 中没有任何
  mutex/atomic（按代码检查），并发读+写不是“读到旧值”而是 UB。
  插入可能 `rehash`（`dense_map.hpp:307-310`），`erase` 会把末尾元素搬到空洞
  （`296-305`），都会让迭代器与元素引用失效。
- **不同 cache 实例**：只要不共享同一个 loader/资源对象，彼此没有共享的可变结构，可并行。
  共享的前提是：
  1. 每个线程只操作自己的 cache（或加锁）；
  2. loader 可重入、不共享可变状态；
  3. 被发布后的资源对象内容只读（资源内容本身没有同步）；
  4. 多线程生成类型 id / meta / monostate 时定义 `ENTT_USE_ATOMIC`。
- **handle 跨线程传递是安全的**：`shared_ptr` 的引用计数是原子的，`resource<T>` 的拷贝/析构
  可跨线程；但**对被指对象的读写仍需同步**。
- `load` 在资源已存在时不消费参数、不调用 loader（`cache.hpp:289-295`），
  但“先查后插”本身不是原子的：两个线程对同一 key 并发 `load` 会各自构造后一个丢弃
  （`dense_map::emplace` 的 `insert_or_do_nothing` 路径），仍是数据竞争。

### 4.3 推荐给编辑器的并行预热结构

```
主线程
  ├─ 构造 levelA_cache、levelB_cache（各自的 resource_cache 实例）
  ├─ 默认预览服务：自己的 cache（只读），或拿 handle 快照
  ├─ 启动 worker A(levelA_cache&)、worker B(levelB_cache&)
  │    每个 worker 只碰自己的 cache；装载完毕后在 cache 内发布 handle
  ├─ worker 结束后 join（建立 happens-before）
  └─ 需要把某关卡“设为当前”时，才在主线程做一次 locator::reset(handle) 或显式传参
```

- 预览线程**不要**在预热期间 `locator::value()`；worker 也不要在预热期间 `locator::emplace`。
- 若必须跨模块暴露服务，用 `handle()` 导出并在接收端 `reset(handle)`，
  这样是“共享同一对象”，而不是“共享可变槽位”。

---

## 5. 关卡结束后的对象归属

| 持有形式 | 谁拥有 | 何时销毁 | 关卡结束的影响 |
|---|---|---|---|
| `locator<Service>` 槽位 | 进程级静态 `shared_ptr` | 下一次 `reset`/`emplace` 且无其他 ref，或程序退出 | **不随关卡结束**；必须手动 `reset()`，否则预览/下一关解析到上一关对象 |
| `locator::handle()`（`node_type`） | 持有者 | 最后一个 handle 释放 | 让旧对象**越过关卡存活**（可能是故意移交，也可能变成泄漏） |
| 关卡自己的 `resource_cache` 条目 | cache | `erase`/`clear`/cache 析构 | 该关卡的对象所有权随 cache 释放；仍在用的 handle 保活 |
| 组件里存的 `entt::resource<T>` | 组件 | 组件销毁/registry 销毁 | 可把资源生命延长到关卡 registry 销毁之后（取决于与 cache 的销毁顺序） |
| 裸 `T&`/`T*`（`operator*` 之外保存下来的） | 无人管理 | — | 所有者释放后悬垂 |
| `registry.ctx()` 中的服务 | 该 registry | registry 析构 | 随关卡 registry 一起销毁（最贴近“关卡级服务”的归属） |

要点：

1. **cache 侧**：`clear()` 或析构只释放 cache 自己那一份引用（`cache.hpp:267-269,381`）；
   只要有 handle（组件、`registry.ctx`、别的 cache 副本、导出的节点）还活着，资源就不析构。
   关卡“结束”不等于资源“销毁”，除非确认没有 handle 逃逸。
2. **locator 侧**：槽位是进程全局的，关卡结束不会自动清理。若 worker 在预热时写了 locator，
   worker 退出后槽位仍然指向那个对象——对象归属变成“进程全局”，与关卡生命周期脱钩。
   这是并行预热里最危险的一种“泄漏 + 串关”组合。
3. **销毁顺序**：若关卡 registry 里存了 `resource<T>`，而 cache 先析构，对象仍由组件保活，
   属正常；反之若组件里存的是裸引用，cache 析构后就悬垂。
   若 `locator` 槽位在关卡结束后仍指向 cache 里的某个对象，而该对象只由槽位持有，
   则它要等到下一次 `reset` 才销毁。
4. **替换不会“通知”任何人**：旧对象的存亡只由 shared_ptr 引用计数决定；
   `locator.md:76-82` 与 `resource.hpp:12-18` 描述的“共享所有权”正是这个机制的文档化表述。

---

## 6. 一句话回答

- **同种服务在两个关卡里各 emplace 一次**：它们写的是同一个进程级槽位，后写者胜；
  重新查询的读者看到新对象，导出过 handle 的读者继续持有旧对象，
  只存了引用的读者在旧对象销毁后悬垂。
- **工作线程不提供隔离**：隔离来自每关独立构造的 cache/registry，而不是线程。
- **并发读写的前提**：同一个 locator 槽位、同一个 cache 实例都必须外部串行化并建立
  happens-before；跨替换保留旧对象只能用 handle；`ENTT_USE_ATOMIC` 只解决库内静态 id，
  解决不了槽位与容器。
- **关卡结束后的归属**：cache 条目随 cache 释放，handle 延长生命周期；
  locator 槽位是进程级的，必须显式重置，否则会串关或泄漏。
