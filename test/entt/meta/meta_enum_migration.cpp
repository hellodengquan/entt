#include <string_view>
#include <unordered_map>
#include <gtest/gtest.h>
#include <entt/core/hashed_string.hpp>
#include <entt/meta/context.hpp>
#include <entt/meta/factory.hpp>
#include <entt/meta/meta.hpp>
#include <entt/meta/resolve.hpp>

namespace {

[[nodiscard]] entt::id_type hash_name(const std::string_view name) {
    return entt::hashed_string::value(name.data(), name.size());
}

// Builds the option dictionary of a reflected enum: every registered option is
// keyed by the name it has been published with, regardless of its integer value.
template<typename Enum>
[[nodiscard]] std::unordered_map<entt::id_type, Enum> options(const entt::meta_type type) {
    std::unordered_map<entt::id_type, Enum> dictionary{};

    for(auto &&[id, data]: type.data()) {
        (void)id;

        if(const auto name = data.name(); !name.empty()) {
            dictionary.emplace(hash_name(name), data.get({}).template cast<Enum>());
        }
    }

    return dictionary;
}

// Migrates a single reflected enum property from the legacy dictionary to the
// one currently open. Matching is driven by the names shared by the two
// dictionaries: underlying integers are never used to identify an option.
//
// All aliases of the source value must resolve to the same target item,
// otherwise the object keeps its original value. Lookup and assignment follow
// the registration (and writability) of the property in the target type.
template<typename Enum>
bool migrate_enum_property(const entt::meta_ctx &source_ctx,
                           const entt::meta_ctx &target_ctx,
                           const entt::meta_type source_owner,
                           const entt::meta_type target_owner,
                           const entt::id_type property,
                           auto &object) {
    const auto source_property = source_owner.data(property);
    const auto target_property = target_owner.data(property);

    if(!source_property || !target_property || target_property.is_const() || (target_property.set_arity() == 0u)) {
        return false;
    }

    const entt::meta_any current = source_property.get(entt::meta_handle{source_ctx, object});

    if(!current) {
        return false;
    }

    const Enum value = current.template cast<Enum>();
    const auto source_options = options<Enum>(source_property.type());
    const auto target_options = options<Enum>(target_property.type());

    bool found{false};
    Enum translated{};

    for(auto &&[name, source_value]: source_options) {
        if(source_value != value) {
            continue;
        }

        const auto it = target_options.find(name);

        if(it == target_options.cend()) {
            continue;
        }

        // two aliases of the source value landing on different target items is ambiguous
        if(found && (it->second != translated)) {
            return false;
        }

        found = true;
        translated = it->second;
    }

    if(!found) {
        return false;
    }

    return target_property.set(entt::meta_handle{target_ctx, object}, translated);
}

} // namespace

struct MetaEnumMigration: ::testing::Test {
    // The two dictionaries may disagree on the underlying integer of an option,
    // therefore slot shares the integer of obsolete while being a distinct entry.
    enum class material : int {
        wood = 0,
        stone = 1,
        metal = 2,
        crystal = 3,
        brick = 4,
        obsolete = 5,
        slot = 5
    };

    enum class difficulty : int {
        easy = 0,
        normal = 1,
        hard = 2,
        veteran = 3
    };

    struct game_object {
        material material_value{material::wood};
        int legacy_only{7};
    };

    struct character: game_object {
        difficulty difficulty_value{difficulty::easy};
    };

    // On-disk representation of a level, as produced by the (simulated) serializer.
    struct level_file {
        int material_value{};
        int difficulty_value{};
    };

    void SetUp() override {
        using namespace entt::literals;

        // legacy dictionary, as shipped with the old level editor
        entt::meta_factory<material>{legacy}
            .type("legacy_material"_hs)
            .data<material::wood>("wood"_hs, "wood")
            .data<material::stone>("rock"_hs, "rock")
            .data<material::stone>("stone"_hs, "stone")
            .data<material::metal>("steel"_hs, "steel")
            .data<material::metal>("metal"_hs, "metal")
            .data<material::crystal>("crystal"_hs, "crystal")
            .data<material::brick>("brick"_hs, "brick")
            .data<material::obsolete>("obsolete"_hs, "obsolete");

        entt::meta_factory<difficulty>{legacy}
            .type("legacy_difficulty"_hs)
            .data<difficulty::easy>("easy"_hs, "easy")
            .data<difficulty::normal>("normal"_hs, "normal")
            .data<difficulty::hard>("hard"_hs, "hard")
            .data<difficulty::veteran>("extreme"_hs, "extreme");

        entt::meta_factory<game_object>{legacy}
            .type("legacy_game_object"_hs)
            .data<&game_object::material_value>("material"_hs, "material")
            .data<&game_object::legacy_only>("legacy_only"_hs, "legacy_only");

        entt::meta_factory<character>{legacy}
            .type("legacy_character"_hs)
            .base<game_object>()
            .data<&character::difficulty_value>("difficulty"_hs, "difficulty")
            .data<&character::difficulty_value>("difficulty_ro"_hs, "difficulty_ro");

        // upgraded dictionary, attached to the level currently open in the editor
        entt::meta_factory<material>{current}
            .type("current_material"_hs)
            .data<material::crystal>("wood"_hs, "wood")
            .data<material::stone>("rock"_hs, "rock")
            .data<material::stone>("stone"_hs, "stone")
            .data<material::metal>("metal"_hs, "metal")
            .data<material::stone>("steel"_hs, "steel")
            .data<material::brick>("crystal"_hs, "crystal")
            .data<material::slot>("slot"_hs, "slot");

        entt::meta_factory<difficulty>{current}
            .type("current_difficulty"_hs)
            .data<difficulty::easy>("easy"_hs, "easy")
            .data<difficulty::hard>("normal"_hs, "normal")
            .data<difficulty::veteran>("hard"_hs, "hard")
            .data<difficulty::veteran>("veteran"_hs, "veteran");

        entt::meta_factory<game_object>{current}
            .type("current_game_object"_hs)
            .data<&game_object::material_value>("material"_hs, "material");

        entt::meta_factory<character>{current}
            .type("current_character"_hs)
            .base<game_object>()
            .data<&character::difficulty_value>("difficulty"_hs, "difficulty")
            .data<nullptr, &character::difficulty_value>("difficulty_ro"_hs, "difficulty_ro");
    }

    void TearDown() override {
        entt::meta_reset(current);
        entt::meta_reset(legacy);
    }

protected:
    entt::meta_ctx legacy{};
    entt::meta_ctx current{};
};

namespace {

template<typename Enum>
bool migrate_game_object(const entt::meta_ctx &source, const entt::meta_ctx &target,
                         const entt::id_type property, MetaEnumMigration::game_object &object) {
    return migrate_enum_property<Enum>(
        source,
        target,
        entt::resolve<MetaEnumMigration::game_object>(source),
        entt::resolve<MetaEnumMigration::game_object>(target),
        property,
        object);
}

template<typename Enum>
bool migrate_character(const entt::meta_ctx &source, const entt::meta_ctx &target,
                       const entt::id_type property, MetaEnumMigration::character &object) {
    return migrate_enum_property<Enum>(
        source,
        target,
        entt::resolve<MetaEnumMigration::character>(source),
        entt::resolve<MetaEnumMigration::character>(target),
        property,
        object);
}

[[nodiscard]] MetaEnumMigration::level_file save_character(const entt::meta_ctx &ctx,
                                                            const MetaEnumMigration::character &object) {
    using namespace entt::literals;

    const auto type = entt::resolve<MetaEnumMigration::character>(ctx);

    return {
        static_cast<int>(type.data("material"_hs).get(entt::meta_handle{ctx, object}).cast<MetaEnumMigration::material>()),
        static_cast<int>(type.data("difficulty"_hs).get(entt::meta_handle{ctx, object}).cast<MetaEnumMigration::difficulty>())};
}

[[nodiscard]] bool load_character(const entt::meta_ctx &ctx,
                                  const MetaEnumMigration::level_file &file,
                                  MetaEnumMigration::character &object) {
    using namespace entt::literals;

    const auto type = entt::resolve<MetaEnumMigration::character>(ctx);

    return type.data("material"_hs).set(entt::meta_handle{ctx, object}, static_cast<MetaEnumMigration::material>(file.material_value))
           && type.data("difficulty"_hs).set(entt::meta_handle{ctx, object}, static_cast<MetaEnumMigration::difficulty>(file.difficulty_value));
}

} // namespace

TEST_F(MetaEnumMigration, RenumberedSharedNameIsTranslated) {
    using namespace entt::literals;

    game_object object{};
    object.material_value = material::wood;

    ASSERT_EQ(static_cast<int>(object.material_value), 0);
    ASSERT_TRUE(migrate_game_object<material>(legacy, current, "material"_hs, object));
    ASSERT_EQ(object.material_value, material::crystal);
    ASSERT_EQ(static_cast<int>(object.material_value), 3);

    // the result must be readable back from the target game object
    const auto readback = entt::resolve<game_object>(current).data("material"_hs).get(entt::meta_handle{current, object});

    ASSERT_TRUE(readback);
    ASSERT_EQ(readback.cast<material>(), material::crystal);
}

TEST_F(MetaEnumMigration, ConvergingAliasesCanBeFlushed) {
    using namespace entt::literals;

    game_object object{};
    object.material_value = material::stone;

    // rock and stone are both registered in the legacy dictionary for this value
    // and both point to stone in the new dictionary: no ambiguity, migration happens
    ASSERT_TRUE(migrate_game_object<material>(legacy, current, "material"_hs, object));
    ASSERT_EQ(object.material_value, material::stone);

    const auto readback = entt::resolve<game_object>(current).data("material"_hs).get(entt::meta_handle{current, object});

    ASSERT_EQ(readback.cast<material>(), material::stone);
}

TEST_F(MetaEnumMigration, DivergingAliasesKeepTheObjectValue) {
    using namespace entt::literals;

    game_object object{};
    object.material_value = material::metal;

    // metal still means metal, but steel has been recycled and means stone now
    ASSERT_FALSE(migrate_game_object<material>(legacy, current, "material"_hs, object));
    ASSERT_EQ(object.material_value, material::metal);

    const auto readback = entt::resolve<game_object>(current).data("material"_hs).get(entt::meta_handle{current, object});

    ASSERT_EQ(readback.cast<material>(), material::metal);
}

TEST_F(MetaEnumMigration, SecondRenumberedSharedName) {
    using namespace entt::literals;

    game_object object{};
    object.material_value = material::crystal;

    ASSERT_EQ(static_cast<int>(object.material_value), 3);
    ASSERT_TRUE(migrate_game_object<material>(legacy, current, "material"_hs, object));
    ASSERT_EQ(object.material_value, material::brick);
    ASSERT_EQ(static_cast<int>(object.material_value), 4);
}

TEST_F(MetaEnumMigration, LegacyOnlyNameIsNotMigrated) {
    using namespace entt::literals;

    game_object object{};
    object.material_value = material::brick;

    // brick exists only in the legacy dictionary, no shared name is available
    ASSERT_FALSE(migrate_game_object<material>(legacy, current, "material"_hs, object));
    ASSERT_EQ(object.material_value, material::brick);
    ASSERT_EQ(static_cast<int>(object.material_value), 4);
}

TEST_F(MetaEnumMigration, IntegerEqualityAloneIsNotIdentity) {
    using namespace entt::literals;

    game_object object{};
    object.material_value = material::obsolete;

    // the new dictionary does contain an option with the same underlying integer,
    // but published as slot rather than obsolete: integers alone cannot identify it
    bool has_equal_integer{false};

    for(auto &&[id, data]: entt::resolve<material>(current).data()) {
        (void)id;
        has_equal_integer = has_equal_integer || (static_cast<int>(data.get({}).cast<material>()) == static_cast<int>(material::obsolete));
    }

    ASSERT_TRUE(has_equal_integer);
    ASSERT_FALSE(migrate_game_object<material>(legacy, current, "material"_hs, object));
    ASSERT_EQ(object.material_value, material::obsolete);
}

TEST_F(MetaEnumMigration, LegalZeroValueIsMigrated) {
    using namespace entt::literals;

    character object{};
    object.difficulty_value = difficulty::easy;

    // zero is a perfectly legal option and must not be mistaken for "no value"
    ASSERT_EQ(static_cast<int>(object.difficulty_value), 0);
    ASSERT_TRUE(migrate_character<difficulty>(legacy, current, "difficulty"_hs, object));
    ASSERT_EQ(object.difficulty_value, difficulty::easy);
    ASSERT_EQ(static_cast<int>(object.difficulty_value), 0);

    const auto readback = entt::resolve<character>(current).data("difficulty"_hs).get(entt::meta_handle{current, object});

    ASSERT_EQ(readback.cast<difficulty>(), difficulty::easy);
}

TEST_F(MetaEnumMigration, RenumberedDifficulty) {
    using namespace entt::literals;

    character object{};
    object.difficulty_value = difficulty::normal;

    ASSERT_EQ(static_cast<int>(object.difficulty_value), 1);
    ASSERT_TRUE(migrate_character<difficulty>(legacy, current, "difficulty"_hs, object));
    ASSERT_EQ(object.difficulty_value, difficulty::hard);
    ASSERT_EQ(static_cast<int>(object.difficulty_value), 2);
}

TEST_F(MetaEnumMigration, RenamedDifficultyIsNotGuessedFromInteger) {
    using namespace entt::literals;

    character object{};
    object.difficulty_value = difficulty::veteran;

    // the legacy name extreme is gone, even though veteran still occupies integer 3
    ASSERT_FALSE(migrate_character<difficulty>(legacy, current, "difficulty"_hs, object));
    ASSERT_EQ(object.difficulty_value, difficulty::veteran);
    ASSERT_EQ(static_cast<int>(object.difficulty_value), 3);
}

TEST_F(MetaEnumMigration, InheritedPropertyFollowsTargetRegistration) {
    using namespace entt::literals;

    character object{};
    object.material_value = material::wood;

    // material is inherited from game_object and looked up through the character
    ASSERT_TRUE(entt::resolve<character>(current).data("material"_hs));
    ASSERT_TRUE(migrate_character<material>(legacy, current, "material"_hs, object));
    ASSERT_EQ(object.material_value, material::crystal);

    const auto readback = entt::resolve<character>(current).data("material"_hs).get(entt::meta_handle{current, object});

    ASSERT_EQ(readback.cast<material>(), material::crystal);
}

TEST_F(MetaEnumMigration, ReadOnlyTargetPropertyIsNotWritten) {
    using namespace entt::literals;

    character object{};
    object.difficulty_value = difficulty::normal;

    // writable in the legacy dictionary, registered as read-only in the target one
    ASSERT_TRUE(entt::resolve<character>(legacy).data("difficulty_ro"_hs));
    ASSERT_TRUE(entt::resolve<character>(current).data("difficulty_ro"_hs).is_const());
    ASSERT_FALSE(migrate_character<difficulty>(legacy, current, "difficulty_ro"_hs, object));
    ASSERT_EQ(object.difficulty_value, difficulty::normal);
}

TEST_F(MetaEnumMigration, PropertyMissingInTargetIsLeftUntouched) {
    using namespace entt::literals;

    game_object object{};
    object.legacy_only = 9;

    ASSERT_TRUE(entt::resolve<game_object>(legacy).data("legacy_only"_hs));
    ASSERT_FALSE(entt::resolve<game_object>(current).data("legacy_only"_hs));
    ASSERT_FALSE(migrate_game_object<int>(legacy, current, "legacy_only"_hs, object));
    ASSERT_EQ(object.legacy_only, 9);
}

TEST_F(MetaEnumMigration, MigratedLevelCanBePersistedAndReadBack) {
    using namespace entt::literals;

    character object{};
    object.material_value = material::wood;
    object.difficulty_value = difficulty::normal;

    ASSERT_TRUE(migrate_character<material>(legacy, current, "material"_hs, object));
    ASSERT_TRUE(migrate_character<difficulty>(legacy, current, "difficulty"_hs, object));
    ASSERT_EQ(object.material_value, material::crystal);
    ASSERT_EQ(object.difficulty_value, difficulty::hard);

    const level_file file = save_character(current, object);

    ASSERT_EQ(file.material_value, static_cast<int>(material::crystal));
    ASSERT_EQ(file.difficulty_value, static_cast<int>(difficulty::hard));

    character restored{};

    ASSERT_TRUE(load_character(current, file, restored));
    ASSERT_EQ(restored.material_value, material::crystal);
    ASSERT_EQ(restored.difficulty_value, difficulty::hard);
    ASSERT_EQ(
        entt::resolve<character>(current).data("material"_hs).get(entt::meta_handle{current, restored}).cast<material>(),
        material::crystal);
    ASSERT_EQ(
        entt::resolve<character>(current).data("difficulty"_hs).get(entt::meta_handle{current, restored}).cast<difficulty>(),
        difficulty::hard);
}
