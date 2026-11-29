#include <cstddef>
#include <memory>
#include <tuple>
#include <utility>
#include <gtest/gtest.h>
#include <entt/container/dense_map.hpp>
#include <entt/core/hashed_string.hpp>
#include <entt/core/iterator.hpp>
#include <entt/resource/cache.hpp>
#include <entt/resource/loader.hpp>
#include <entt/resource/resource.hpp>
#include "../../common/linter.hpp"
#include "../../common/throwing_allocator.hpp"
#include "../../common/value_type.h"

template<typename Type>
struct loader {
    using result_type = std::shared_ptr<Type>;

    template<typename... Args>
    result_type operator()(Args &&...args) const {
        return std::make_shared<Type>(std::forward<Args>(args)...);
    }

    template<typename Func>
    result_type operator()(test::other_empty, Func &&func) const {
        return std::forward<Func>(func)();
    }

    template<typename... Args>
    result_type operator()(test::empty) const {
        return {};
    }
};

TEST(ResourceCache, Functionalities) {
    using namespace entt::literals;

    entt::resource_cache<int> cache;

    ASSERT_NO_THROW([[maybe_unused]] auto alloc = cache.get_allocator());

    ASSERT_TRUE(cache.empty());
    ASSERT_EQ(cache.size(), 0u);

    ASSERT_EQ(cache.begin(), cache.end());
    ASSERT_EQ(std::as_const(cache).begin(), std::as_const(cache).end());
    ASSERT_EQ(cache.cbegin(), cache.cend());

    ASSERT_FALSE(cache.contains("resource"_hs));

    cache.load("resource"_hs, 2);

    ASSERT_FALSE(cache.empty());
    ASSERT_EQ(cache.size(), 1u);

    ASSERT_NE(cache.begin(), cache.end());
    ASSERT_NE(std::as_const(cache).begin(), std::as_const(cache).end());
    ASSERT_NE(cache.cbegin(), cache.cend());

    ASSERT_TRUE(cache.contains("resource"_hs));

    cache.clear();

    ASSERT_TRUE(cache.empty());
    ASSERT_EQ(cache.size(), 0u);

    ASSERT_EQ(cache.begin(), cache.end());
    ASSERT_EQ(std::as_const(cache).begin(), std::as_const(cache).end());
    ASSERT_EQ(cache.cbegin(), cache.cend());

    ASSERT_FALSE(cache.contains("resource"_hs));
}

TEST(ResourceCache, Constructors) {
    using namespace entt::literals;

    entt::resource_cache<int> cache;

    cache = entt::resource_cache<int>{std::allocator<int>{}};
    cache = entt::resource_cache<int>{entt::resource_loader<int>{}, std::allocator<float>{}};

    cache.load("resource"_hs, 2u);

    entt::resource_cache<int> temp{cache, cache.get_allocator()};
    const entt::resource_cache<int> other{std::move(temp), cache.get_allocator()};

    ASSERT_EQ(cache.size(), 1u);
    ASSERT_EQ(other.size(), 1u);
}

TEST(ResourceCache, Copy) {
    using namespace entt::literals;

    entt::resource_cache<std::size_t> cache;
    cache.load("resource"_hs, 3u);

    entt::resource_cache<std::size_t> other{cache};

    ASSERT_TRUE(cache.contains("resource"_hs));
    ASSERT_TRUE(other.contains("resource"_hs));

    cache.load("foo"_hs, 2u);
    cache.load("bar"_hs, 1u);
    other.load("quux"_hs, 0u);
    other = cache;

    ASSERT_TRUE(other.contains("resource"_hs));
    ASSERT_TRUE(other.contains("foo"_hs));
    ASSERT_TRUE(other.contains("bar"_hs));
    ASSERT_FALSE(other.contains("quux"_hs));

    ASSERT_EQ(other["resource"_hs], 3u);
    ASSERT_EQ(other["foo"_hs], 2u);
    ASSERT_EQ(other["bar"_hs], 1u);
}

TEST(ResourceCache, Move) {
    using namespace entt::literals;

    entt::resource_cache<std::size_t> cache;
    cache.load("resource"_hs, 3u);

    entt::resource_cache<std::size_t> other{std::move(cache)};

    test::is_initialized(cache);

    ASSERT_TRUE(cache.empty());
    ASSERT_TRUE(other.contains("resource"_hs));

    cache = other;
    cache.load("foo"_hs, 2u);
    cache.load("bar"_hs, 1u);
    other.load("quux"_hs, 0u);
    other = std::move(cache);
    test::is_initialized(cache);

    ASSERT_TRUE(cache.empty());
    ASSERT_TRUE(other.contains("resource"_hs));
    ASSERT_TRUE(other.contains("foo"_hs));
    ASSERT_TRUE(other.contains("bar"_hs));
    ASSERT_FALSE(other.contains("quux"_hs));

    ASSERT_EQ(other["resource"_hs], 3u);
    ASSERT_EQ(other["foo"_hs], 2u);
    ASSERT_EQ(other["bar"_hs], 1u);
}

TEST(ResourceCache, Iterator) {
    using namespace entt::literals;

    using iterator = entt::resource_cache<int>::iterator;

    testing::StaticAssertTypeEq<iterator::value_type, std::pair<entt::id_type, entt::resource<int>>>();
    testing::StaticAssertTypeEq<iterator::pointer, entt::input_iterator_pointer<std::pair<entt::id_type, entt::resource<int>>>>();
    testing::StaticAssertTypeEq<iterator::reference, std::pair<entt::id_type, entt::resource<int>>>();

    entt::resource_cache<int> cache;
    cache.load("resource"_hs, 2);

    iterator end{cache.begin()};
    iterator begin{};
    begin = cache.end();
    std::swap(begin, end);

    ASSERT_EQ(begin, cache.begin());
    ASSERT_EQ(end, cache.end());
    ASSERT_NE(begin, end);

    ASSERT_EQ(begin++, cache.begin());
    ASSERT_EQ(begin--, cache.end());

    ASSERT_EQ(begin + 1, cache.end());
    ASSERT_EQ(end - 1, cache.begin());

    ASSERT_EQ(++begin, cache.end());
    ASSERT_EQ(--begin, cache.begin());

    ASSERT_EQ(begin += 1, cache.end());
    ASSERT_EQ(begin -= 1, cache.begin());

    ASSERT_EQ(begin + (end - begin), cache.end());
    ASSERT_EQ(begin - (begin - end), cache.end());

    ASSERT_EQ(end - (end - begin), cache.begin());
    ASSERT_EQ(end + (begin - end), cache.begin());

    ASSERT_EQ(begin[0u].first, cache.begin()->first);
    ASSERT_EQ(begin[0u].second, (*cache.begin()).second);

    ASSERT_LT(begin, end);
    ASSERT_LE(begin, cache.begin());

    ASSERT_GT(end, begin);
    ASSERT_GE(end, cache.end());

    cache.load("other"_hs, 3);
    begin = cache.begin();

    ASSERT_EQ(begin[0u].first, "resource"_hs);
    ASSERT_EQ(begin[1u].second, 3);
}

TEST(ResourceCache, ConstIterator) {
    using namespace entt::literals;

    using iterator = entt::resource_cache<int>::const_iterator;

    testing::StaticAssertTypeEq<iterator::value_type, std::pair<entt::id_type, entt::resource<const int>>>();
    testing::StaticAssertTypeEq<iterator::pointer, entt::input_iterator_pointer<std::pair<entt::id_type, entt::resource<const int>>>>();
    testing::StaticAssertTypeEq<iterator::reference, std::pair<entt::id_type, entt::resource<const int>>>();

    entt::resource_cache<int> cache;
    cache.load("resource"_hs, 2);

    iterator cend{cache.cbegin()};
    iterator cbegin{};
    cbegin = cache.cend();
    std::swap(cbegin, cend);

    ASSERT_EQ(cbegin, cache.cbegin());
    ASSERT_EQ(cend, cache.cend());
    ASSERT_NE(cbegin, cend);

    ASSERT_EQ(cbegin++, cache.cbegin());
    ASSERT_EQ(cbegin--, cache.cend());

    ASSERT_EQ(cbegin + 1, cache.cend());
    ASSERT_EQ(cend - 1, cache.cbegin());

    ASSERT_EQ(++cbegin, cache.cend());
    ASSERT_EQ(--cbegin, cache.cbegin());

    ASSERT_EQ(cbegin += 1, cache.cend());
    ASSERT_EQ(cbegin -= 1, cache.cbegin());

    ASSERT_EQ(cbegin + (cend - cbegin), cache.cend());
    ASSERT_EQ(cbegin - (cbegin - cend), cache.cend());

    ASSERT_EQ(cend - (cend - cbegin), cache.cbegin());
    ASSERT_EQ(cend + (cbegin - cend), cache.cbegin());

    ASSERT_EQ(cbegin[0u].first, cache.cbegin()->first);
    ASSERT_EQ(cbegin[0u].second, (*cache.cbegin()).second);

    ASSERT_LT(cbegin, cend);
    ASSERT_LE(cbegin, cache.cbegin());

    ASSERT_GT(cend, cbegin);
    ASSERT_GE(cend, cache.cend());

    cache.load("other"_hs, 3);
    cbegin = cache.cbegin();

    ASSERT_EQ(cbegin[0u].first, "resource"_hs);
    ASSERT_EQ(cbegin[1u].second, 3);
}

TEST(ResourceCache, IteratorConversion) {
    using namespace entt::literals;

    entt::resource_cache<int> cache;
    cache.load("resource"_hs, 2);

    const entt::resource_cache<int>::iterator it = cache.begin();
    entt::resource_cache<int>::const_iterator cit = it;

    testing::StaticAssertTypeEq<decltype(*it), std::pair<entt::id_type, entt::resource<int>>>();
    testing::StaticAssertTypeEq<decltype(*cit), std::pair<entt::id_type, entt::resource<const int>>>();

    ASSERT_EQ(it->first, "resource"_hs);
    ASSERT_EQ((*it).second, 2);
    ASSERT_EQ(it->first, cit->first);
    ASSERT_EQ((*it).second, (*cit).second);

    ASSERT_EQ(it - cit, 0);
    ASSERT_EQ(cit - it, 0);
    ASSERT_LE(it, cit);
    ASSERT_LE(cit, it);
    ASSERT_GE(it, cit);
    ASSERT_GE(cit, it);
    ASSERT_EQ(it, cit);
    ASSERT_NE(++cit, it);
}

TEST(ResourceCache, Load) {
    using namespace entt::literals;

    entt::resource_cache<int> cache;
    entt::resource_cache<int>::iterator it;
    bool result{};

    ASSERT_TRUE(cache.empty());
    ASSERT_EQ(cache.size(), 0u);
    ASSERT_EQ(cache["resource"_hs], entt::resource<int>{});
    ASSERT_EQ(std::as_const(cache)["resource"_hs], entt::resource<const int>{});
    ASSERT_FALSE(cache.contains("resource"_hs));

    std::tie(it, result) = cache.load("resource"_hs, 1);

    ASSERT_TRUE(result);
    ASSERT_EQ(cache.size(), 1u);
    ASSERT_EQ(it, --cache.end());
    ASSERT_TRUE(cache.contains("resource"_hs));
    ASSERT_NE(cache["resource"_hs], entt::resource<int>{});
    ASSERT_NE(std::as_const(cache)["resource"_hs], entt::resource<const int>{});
    ASSERT_EQ(it->first, "resource"_hs);
    ASSERT_EQ(it->second, 1);

    std::tie(it, result) = cache.load("resource"_hs, 2);

    ASSERT_FALSE(result);
    ASSERT_EQ(cache.size(), 1u);
    ASSERT_EQ(it, --cache.end());
    ASSERT_EQ(it->second, 1);

    std::tie(it, result) = cache.force_load("resource"_hs, 3);

    ASSERT_TRUE(result);
    ASSERT_EQ(cache.size(), 1u);
    ASSERT_EQ(it, --cache.end());
    ASSERT_EQ(it->second, 3);
}

TEST(ResourceCache, Erase) {
    constexpr std::size_t resource_count = 5u;
    entt::resource_cache<std::size_t> cache;

    for(std::size_t next{}; next < resource_count; ++next) {
        cache.load(static_cast<entt::id_type>(next), next);
    }

    ASSERT_EQ(cache.size(), resource_count);

    for(std::size_t next{}; next < resource_count; ++next) {
        ASSERT_TRUE(cache.contains(static_cast<entt::id_type>(next)));
    }

    auto it = cache.erase(++cache.begin());
    it = cache.erase(it, it + 1);

    ASSERT_EQ((--cache.end())->first, 2u);
    ASSERT_EQ(cache.erase(2u), 1u);
    ASSERT_EQ(cache.erase(2u), 0u);

    ASSERT_EQ(cache.size(), 2u);

    ASSERT_EQ(it, ++cache.begin());
    ASSERT_EQ(cache.begin()->first, 0u);
    ASSERT_EQ((--cache.end())->first, 3u);

    for(std::size_t next{}; next < resource_count; ++next) {
        if(next == 1u || next == 2u || next == 4u) {
            ASSERT_FALSE(cache.contains(static_cast<entt::id_type>(next)));
        } else {
            ASSERT_TRUE(cache.contains(static_cast<entt::id_type>(next)));
        }
    }

    cache.erase(cache.begin(), cache.end());

    for(std::size_t next{}; next < resource_count; ++next) {
        ASSERT_FALSE(cache.contains(static_cast<entt::id_type>(next)));
    }

    ASSERT_EQ(cache.size(), 0u);
}

TEST(ResourceCache, Indexing) {
    using namespace entt::literals;

    entt::resource_cache<int> cache;

    ASSERT_FALSE(cache.contains("resource"_hs));
    ASSERT_FALSE(cache["resource"_hs]);
    ASSERT_FALSE(std::as_const(cache)["resource"_hs]);

    cache.load("resource"_hs, 1);

    ASSERT_TRUE(cache.contains("resource"_hs));
    ASSERT_EQ(std::as_const(cache)["resource"_hs], 1);
    ASSERT_EQ(cache["resource"_hs], 1);
}

TEST(ResourceCache, LoaderDispatching) {
    using namespace entt::literals;

    entt::resource_cache<int, loader<int>> cache;
    cache.force_load("resource"_hs, 1);

    ASSERT_TRUE(cache.contains("resource"_hs));
    ASSERT_EQ(cache["resource"_hs], 1);

    cache.force_load("resource"_hs, test::other_empty{}, []() { return std::make_shared<int>(2); });

    ASSERT_TRUE(cache.contains("resource"_hs));
    ASSERT_EQ(cache["resource"_hs], 2);
}

TEST(ResourceCache, BrokenLoader) {
    using namespace entt::literals;

    entt::resource_cache<int, loader<int>> cache;
    cache.load("resource"_hs, test::empty{});

    ASSERT_TRUE(cache.contains("resource"_hs));
    ASSERT_FALSE(cache["resource"_hs]);

    cache.force_load("resource"_hs, 2);

    ASSERT_TRUE(cache.contains("resource"_hs));
    ASSERT_TRUE(cache["resource"_hs]);
}

TEST(ResourceCache, ThrowingAllocator) {
    using namespace entt::literals;

    entt::resource_cache<std::size_t, entt::resource_loader<std::size_t>, test::throwing_allocator<std::size_t>> cache{};
    cache.get_allocator().throw_counter<entt::internal::dense_map_node<entt::id_type, std::shared_ptr<std::size_t>>>(0u);

    ASSERT_THROW(cache.load("resource"_hs), test::throwing_allocator_exception);
    ASSERT_FALSE(cache.contains("resource"_hs));

    cache.get_allocator().throw_counter<entt::internal::dense_map_node<entt::id_type, std::shared_ptr<std::size_t>>>(0u);

    ASSERT_THROW(cache.force_load("resource"_hs), test::throwing_allocator_exception);
    ASSERT_FALSE(cache.contains("resource"_hs));
}

namespace {

// A level asset name can refer both to a texture and to the collision data of
// the same level. These types model the two kinds of resources that may share
// an identifier while living in different caches and therefore in different
// slots.
struct texture {
    explicit texture(int quality = 0)
        : quality{quality} {}

    int quality;
};

struct collision_data {
    explicit collision_data(int version = 0)
        : version{version} {}

    int version;
};

// Loader that records how many times it actually produced a resource. The
// cache keeps a copy of the loader, hence the shared state used to inspect the
// number of reloads from the outside. It can also be asked to fail on demand,
// in which case the loader returns an empty shared pointer rather than a valid
// resource.
template<typename Type>
struct tracking_loader {
    using result_type = std::shared_ptr<Type>;

    std::shared_ptr<int> load_count{std::make_shared<int>(0)};
    std::shared_ptr<bool> fail{std::make_shared<bool>(false)};

    template<typename... Args>
    result_type operator()(Args &&...args) const {
        ++(*load_count);

        if(*fail) {
            return {};
        }

        return std::make_shared<Type>(std::forward<Args>(args)...);
    }
};

// Alternate loading strategy for the same resource type. Because the loader
// type is part of the cache type, caches backed by different loaders don't
// share their slots even when the resource type and the identifiers match.
template<typename Type>
struct alternate_loader {
    using result_type = std::shared_ptr<Type>;

    std::shared_ptr<int> load_count{std::make_shared<int>(0)};

    template<typename... Args>
    result_type operator()(Args &&...args) const {
        ++(*load_count);
        return std::make_shared<Type>(std::forward<Args>(args)...);
    }
};

} // namespace

TEST(ResourceCache, IndependentSlotsPerTypeAndLoader) {
    using namespace entt::literals;

    // The same level asset name identifies both a texture and its collision
    // data: the two caches own independent slots for the same identifier.
    entt::resource_cache<texture, tracking_loader<texture>> textures;
    entt::resource_cache<collision_data, tracking_loader<collision_data>> collisions;

    auto texture_loader = textures.loader();
    auto collision_loader = collisions.loader();

    auto [texture_it, texture_inserted] = textures.load("level/hero"_hs, 0);
    auto [collision_it, collision_inserted] = collisions.load("level/hero"_hs, 1);

    ASSERT_TRUE(texture_inserted);
    ASSERT_TRUE(collision_inserted);
    ASSERT_EQ(*texture_loader.load_count, 1);
    ASSERT_EQ(*collision_loader.load_count, 1);
    ASSERT_EQ(texture_it->second->quality, 0);
    ASSERT_EQ(collision_it->second->version, 1);

    // A second load with the same identifier hits the existing slot and does
    // not invoke the loader: the caller can distinguish a lookup from a reload.
    auto [cached_it, cached_inserted] = textures.load("level/hero"_hs, 2);

    ASSERT_FALSE(cached_inserted);
    ASSERT_EQ(cached_it, texture_it);
    ASSERT_EQ(*texture_loader.load_count, 1);
    ASSERT_EQ(cached_it->second->quality, 0);

    // force_load always reloads, even when the slot already contains a
    // resource: this is the path used when switching graphics quality.
    auto [reloaded_it, reloaded_inserted] = textures.force_load("level/hero"_hs, 4);

    ASSERT_TRUE(reloaded_inserted);
    ASSERT_EQ(*texture_loader.load_count, 2);
    ASSERT_EQ(reloaded_it->second->quality, 4);

    // Operations on the texture cache never touch the collision data slot.
    ASSERT_TRUE(collisions.contains("level/hero"_hs));
    ASSERT_EQ(collisions["level/hero"_hs]->version, 1);
    ASSERT_EQ(*collision_loader.load_count, 1);

    // Caches backed by different loading strategies have independent slots as
    // well, even for identical resource types and identifiers.
    entt::resource_cache<texture, alternate_loader<texture>> alternate{alternate_loader<texture>{}};
    auto alternate_state = alternate.loader();

    auto [alternate_it, alternate_inserted] = alternate.load("level/hero"_hs, 3);

    ASSERT_TRUE(alternate_inserted);
    ASSERT_EQ(*alternate_state.load_count, 1);
    ASSERT_EQ(alternate_it->second->quality, 3);
    ASSERT_NE(alternate["level/hero"_hs], textures["level/hero"_hs]);
    ASSERT_EQ(*texture_loader.load_count, 2);
}

TEST(ResourceCache, SharedOwnershipOfHandles) {
    using namespace entt::literals;

    entt::resource_cache<texture, tracking_loader<texture>> cache;

    const auto load_result = cache.load("level/hero"_hs, 0);
    ASSERT_TRUE(load_result.second);

    // A game object gets a handle from the cache: the handle shares ownership
    // of the resource with the slot stored in the cache. A named pointer pins
    // the ownership count, since the cache accessors return handles by value.
    entt::resource<texture> object_handle = cache["level/hero"_hs];
    const std::shared_ptr<texture> pinned = object_handle.handle();

    ASSERT_TRUE(object_handle);
    ASSERT_EQ(object_handle->quality, 0);
    // Owners: the cache slot, the game object handle and the pinned pointer.
    ASSERT_EQ(pinned.use_count(), 3l);

    // Switching quality replaces the slot with a freshly loaded resource. The
    // old handle held by the game object still owns the previous resource and
    // remains valid, while the cache now points at the new one.
    cache.force_load("level/hero"_hs, 4);

    ASSERT_TRUE(object_handle);
    ASSERT_EQ(object_handle->quality, 0);
    // The cache dropped its ownership of the old resource: two owners remain.
    ASSERT_EQ(pinned.use_count(), 2l);
    ASSERT_NE(cache["level/hero"_hs], object_handle);
    ASSERT_EQ(cache["level/hero"_hs]->quality, 4);

    // Erasing the slot drops the cache's ownership only. Outstanding handles
    // keep their resource alive until the last owner releases it.
    ASSERT_EQ(cache.erase("level/hero"_hs), 1u);
    ASSERT_FALSE(cache.contains("level/hero"_hs));
    ASSERT_FALSE(cache["level/hero"_hs]);
    ASSERT_TRUE(object_handle);
    ASSERT_EQ(pinned.use_count(), 2l);
    ASSERT_EQ(object_handle->quality, 0);
}

TEST(ResourceCache, FailedReloadPoisonedSlotAndOutstandingHandle) {
    using namespace entt::literals;

    entt::resource_cache<texture, tracking_loader<texture>> cache;
    auto loader = cache.loader();

    // A game object keeps a handle to the currently loaded, valid texture.
    cache.load("level/hero"_hs, 0);
    entt::resource<texture> object_handle = cache["level/hero"_hs];
    const auto previous = object_handle.handle();

    ASSERT_TRUE(cache["level/hero"_hs]);
    ASSERT_EQ(*loader.load_count, 1);

    // A quality switch reloads the texture, but the loader fails to produce a
    // valid resource and returns an empty handle.
    *loader.fail = true;
    cache.force_load("level/hero"_hs, 4);

    ASSERT_EQ(*loader.load_count, 2);

    // Shared ownership keeps the old resource alive on the game object side:
    // the outstanding handle is untouched and still refers to the valid asset.
    ASSERT_TRUE(object_handle);
    ASSERT_EQ(object_handle.handle(), previous);
    ASSERT_EQ(object_handle->quality, 0);
    ASSERT_EQ(previous.use_count(), 2l);

    // Deviation from the "retain the last usable asset" requirement: force_load
    // unconditionally assigns the loader result, therefore the resource that
    // can be looked up in the cache is now an empty, invalid handle even though
    // a usable asset existed before the failed reload.
    ASSERT_TRUE(cache.contains("level/hero"_hs));
    ASSERT_FALSE(cache["level/hero"_hs]);

    // A plain load cannot repair the slot either: it finds the invalid entry
    // and returns it without invoking the loader again, so the cache keeps
    // serving an unusable handle while valid assets remain alive only on the
    // owners of outstanding handles.
    auto [it, reinserted] = cache.load("level/hero"_hs, 8);

    ASSERT_FALSE(reinserted);
    ASSERT_FALSE(it->second);
    ASSERT_EQ(*loader.load_count, 2);
}

// Contract for the desired "retain usable assets" behavior. Disabled because
// force_load currently overwrites the slot even when the loader returns an
// invalid handle (see FailedReloadPoisonedSlotAndOutstandingHandle for the
// characterization of the current behavior). Re-enable once the cache keeps
// the previous valid resource when a reload produces nothing usable.
TEST(ResourceCache, DISABLED_RetainsUsableAssetOnFailedReload) {
    using namespace entt::literals;

    entt::resource_cache<texture, tracking_loader<texture>> cache;
    auto loader = cache.loader();

    cache.load("level/hero"_hs, 0);
    const auto previous = cache["level/hero"_hs];

    *loader.fail = true;
    auto [it, inserted] = cache.force_load("level/hero"_hs, 4);

    ASSERT_TRUE(inserted);
    ASSERT_EQ(*loader.load_count, 2);

    // The failed reload must not destroy the last usable asset: the cache must
    // keep serving the previous, still valid resource.
    ASSERT_TRUE(cache.contains("level/hero"_hs));
    ASSERT_TRUE(it->second);
    ASSERT_TRUE(cache["level/hero"_hs]);
    ASSERT_EQ(cache["level/hero"_hs], previous);
    ASSERT_EQ(cache["level/hero"_hs]->quality, 0);
}
