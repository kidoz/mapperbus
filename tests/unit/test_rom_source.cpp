#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include "../support/dcs_rom.hpp"
#include "../support/fds_image.hpp"
#include "../support/flash_rom.hpp"
#include "../support/mapper225_rom.hpp"
#include "../support/mapper230_rom.hpp"
#include "../support/mapper233_rom.hpp"
#include "../support/mapper234_rom.hpp"
#include "../support/mapper235_rom.hpp"
#include "../support/mapper236_rom.hpp"
#include "../support/mapper237_rom.hpp"
#include "../support/mapper238_rom.hpp"
#include "../support/mapper241_rom.hpp"
#include "../support/mapper242_rom.hpp"
#include "../support/mapper244_rom.hpp"
#include "../support/mapper245_rom.hpp"
#include "../support/mapper246_rom.hpp"
#include "../support/mapper252_rom.hpp"
#include "../support/mapper253_rom.hpp"
#include "../support/mapper254_rom.hpp"
#include "../support/rom_archive.hpp"
#include "app/async_fds_bios_validation.hpp"
#include "app/async_rom_loader.hpp"
#include "app/configuration.hpp"
#include "app/emulation_session.hpp"
#include "app/rom_source.hpp"
#include "core/binary_file.hpp"
#include "core/mappers/mapper_registry.hpp"
#include "core/state/state.hpp"
#include "platform/audio/null_audio.hpp"
#include "platform/input/null_input.hpp"
#include "platform/video/null_video.hpp"

namespace mapperbus::app {
namespace {
using core::Byte;

struct ArchiveFixture {
    std::filesystem::path root =
        std::filesystem::temp_directory_path() /
        ("mapperbus-archive-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ArchiveFixture() {
        std::filesystem::create_directories(root);
        core::register_builtin_mappers();
    }
    ~ArchiveFixture() {
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }
};

std::vector<Byte> make_rom(Byte value = 42, bool battery = false) {
    std::vector<Byte> bytes(16 + 16384, 0);
    bytes[0] = 'N';
    bytes[1] = 'E';
    bytes[2] = 'S';
    bytes[3] = 0x1A;
    bytes[4] = 1;
    bytes[6] = battery ? 2 : 0;
    // LDA #value; STA $6000; JMP $8005.
    const Byte program[] = {0xA9, value, 0x8D, 0x00, 0x60, 0x4C, 0x05, 0x80};
    std::copy(std::begin(program), std::end(program), bytes.begin() + 16);
    bytes[bytes.size() - 4] = 0;
    bytes[bytes.size() - 3] = 0x80;
    return bytes;
}

using Member = mapperbus::tests::ArchiveMember;
using mapperbus::tests::write_archive;

TEST_CASE("Owned PRG-only files preserve borrowed-image identity, banks and snapshots",
          "[rom-source][cartridge][memory]") {
    ArchiveFixture fixture;
    for (bool legacy : {false, true})
        for (bool trainer : {false, true})
            for (bool padding : {false, true}) {
                const std::size_t start = trainer ? 528U : 16U;
                std::vector<Byte> bytes(start + 1024U * 1024U + (padding ? 1024U : 0U));
                const std::array<Byte, 16> header = {'N',
                                                     'E',
                                                     'S',
                                                     0x1AU,
                                                     64U,
                                                     0U,
                                                     static_cast<Byte>(0xF1U | (trainer ? 4U : 0U)),
                                                     static_cast<Byte>(legacy ? 0x10U : 0x18U),
                                                     0U,
                                                     0U,
                                                     0U,
                                                     static_cast<Byte>(legacy ? 0U : 7U),
                                                     0U,
                                                     0U,
                                                     0U,
                                                     0U};
                std::ranges::copy(header, bytes.begin());
                std::fill(
                    bytes.begin() + 16U, bytes.begin() + static_cast<std::ptrdiff_t>(start), 0xA5U);
                for (std::size_t i = start; i < bytes.size(); ++i)
                    bytes[i] = static_cast<Byte>((i - start) ^ ((i - start) >> 12U));
                const auto path = fixture.root / "owned (E).nes";
                REQUIRE(core::write_binary_file_atomic(path.string(), bytes, "test image"));
                auto owned = core::Cartridge::from_file(path.string());
                auto borrowed = core::Cartridge::from_data(bytes, path.string());
                REQUIRE(owned);
                REQUIRE(borrowed);
                REQUIRE(owned->content_hash() == core::rom_sha256(bytes));
                REQUIRE(owned->base_content_hash() == borrowed->base_content_hash());
                REQUIRE(owned->header().region == borrowed->header().region);
                REQUIRE(owned->mirror_mode() == borrowed->mirror_mode());
                for (unsigned bank = 0U; bank < 256U; ++bank) {
                    owned->write_expansion(0x5FF8U, static_cast<Byte>(bank));
                    borrowed->write_expansion(0x5FF8U, static_cast<Byte>(bank));
                    for (core::Address a : {0x8000U, 0x8001U, 0x8123U, 0x8FFFU}) {
                        const auto expected = static_cast<Byte>((a & 0xFFFU) ^ bank);
                        REQUIRE(owned->read_prg(a) == expected);
                        REQUIRE(borrowed->read_prg(a) == expected);
                    }
                }
                owned->write_chr(0x123U, 0xA7U);
                borrowed->write_chr(0x123U, 0xA7U);
                core::StateWriter a, b;
                owned->save_state(a);
                borrowed->save_state(b);
                REQUIRE(a.data() == b.data());
                auto disk =
                    core::read_binary_file_capped(path.string(), bytes.size(), "test image");
                REQUIRE(disk);
                REQUIRE(*disk == bytes);
                std::ranges::fill(bytes, 0U);
                REQUIRE(owned->read_prg(0x8000U) == 255U);
                REQUIRE(borrowed->read_prg(0x8000U) == 255U);
            }
}

// Keep battery files in the fixture instead of the user's application data.
class TestDataHome {
  public:
    explicit TestDataHome(const std::filesystem::path& root) {
        if (const char* original = std::getenv(variable())) {
            original_ = original;
        }
        set(root.string());
    }
    ~TestDataHome() {
        if (original_) {
            set(*original_);
        } else {
#if defined(_WIN32)
            (void)_putenv_s(variable(), "");
#else
            (void)unsetenv(variable());
#endif
        }
    }

  private:
    static const char* variable() {
#if defined(_WIN32)
        return "APPDATA";
#elif defined(__APPLE__)
        return "HOME";
#else
        return "XDG_DATA_HOME";
#endif
    }
    static void set(const std::string& value) {
#if defined(_WIN32)
        (void)_putenv_s(variable(), value.c_str());
#else
        (void)setenv(variable(), value.c_str(), 1);
#endif
    }
    std::optional<std::string> original_;
};
} // namespace

TEST_CASE("ZIP and 7z ROMs match raw media identity and member region", "[app][archive]") {
    ArchiveFixture fixture;
    const auto bytes = make_rom();
    for (bool seven_zip : {false, true}) {
        const auto path = fixture.root / (seven_zip ? "collection.7z" : "collection.ZIP");
        write_archive(path, {{"readme.txt", {}}, {"nested/Game (E).NES", bytes}}, seven_zip);
        core::Emulator emulator;
        auto loaded = load_rom_source(emulator, path.string());
        INFO((loaded ? "loaded" : loaded.error()));
        REQUIRE(loaded);
        CHECK(*loaded == "nested/Game (E).NES");
        CHECK(emulator.region() == core::Region::PAL);
        CHECK(emulator.content_hash() == core::rom_sha256(bytes));
        const auto raw = fixture.root / "Game (E).nes";
        REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "test ROM"));
        core::Emulator reference;
        REQUIRE(load_rom_source(reference, raw.string()));
        reference.reset();
        reference.step_frame();
        emulator.reset();
        REQUIRE(emulator.load_state(reference.save_state()));
    }
}

TEST_CASE("Archive member selection is explicit and rejects ambiguity", "[app][archive]") {
    ArchiveFixture fixture;
    const auto path = fixture.root / "games.zip";
    write_archive(path, {{"first.nes", make_rom(1)}, {"folder/second.nes", make_rom(2)}});
    core::Emulator emulator;
    auto ambiguous = load_rom_source(emulator, path.string());
    REQUIRE_FALSE(ambiguous);
    CHECK(ambiguous.error().find("--entry") != std::string::npos);
    CHECK(ambiguous.error().find("folder/second.nes") != std::string::npos);
    REQUIRE(load_rom_source(emulator, path.string(), "folder/second.nes"));
    CHECK(emulator.content_hash() == core::rom_sha256(make_rom(2)));
    const auto before = emulator.content_hash();
    CHECK_FALSE(load_rom_source(emulator, path.string(), "missing.nes"));
    CHECK(emulator.content_hash() == before);
    write_archive(path, {{"same.nes", make_rom(1)}, {"same.nes", make_rom(2)}});
    CHECK_FALSE(load_rom_source(emulator, path.string(), "same.nes"));
    CHECK(emulator.content_hash() == before);
}

TEST_CASE("Archived NES 2.0 region overrides the member filename", "[app][archive]") {
    ArchiveFixture fixture;
    auto bytes = make_rom();
    bytes[7] = 8;
    const auto path = fixture.root / "game.zip";
    write_archive(path, {{"Game (E).nes", bytes}});
    core::Emulator emulator;
    REQUIRE(load_rom_source(emulator, path.string()));
    CHECK(emulator.region() == core::Region::NTSC);
}

TEST_CASE("Archived and raw copies reuse identified states without sibling imports",
          "[app][archive]") {
    ArchiveFixture fixture;
    const auto raw = fixture.root / "game.nes";
    const auto zipped = fixture.root / "collection.zip";
    const auto bytes = make_rom();
    REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "test ROM"));
    write_archive(zipped, {{"renamed.nes", bytes}});
    EmulationSession session(std::make_unique<platform::NullVideo>(),
                             std::make_unique<platform::NullAudio>(),
                             std::make_unique<platform::NullInput>());
    StateStorageSettings settings;
    settings.directory = fixture.root / "states";
    session.set_state_storage(settings);
    REQUIRE(session.open_rom(raw.string()));
    REQUIRE(session.save_state());
    const auto state_path = session.state_path_for_slot();
    REQUIRE(session.open_rom(zipped.string()));
    CHECK(session.state_path_for_slot() == state_path);
    REQUIRE(session.load_state());
    REQUIRE(core::write_binary_file_atomic(
        legacy_state_path(zipped, 1).string(), session.emulator().save_state(), "legacy state"));
    auto missing = session.state_load_path_for_slot(1);
    REQUIRE(missing);
    CHECK(*missing == session.state_path_for_slot(1));
    CHECK_FALSE(session.load_state(1));
    CHECK_FALSE(load_rom_source(session.emulator(), raw.string(), "unexpected.nes"));
}

TEST_CASE("Controller game preferences follow content across raw, ZIP and 7z sources",
          "[app][archive][game-controllers]") {
    ArchiveFixture fixture;
    const auto raw = fixture.root / "game.nes";
    const auto bytes = make_rom();
    REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "test ROM"));
    EmulationSession session(std::make_unique<platform::NullVideo>(),
                             std::make_unique<platform::NullAudio>(),
                             std::make_unique<platform::NullInput>());
    MapperBusConfiguration configuration;
    REQUIRE(session.open_rom(raw.string()));
    const auto identity = session.game_identity();
    const ControllerHardwareSettings hori{core::ControllerMode::HoriFourPlayer,
                                          core::ControllerWiring::RfFamicom,
                                          core::ControllerTiming::RfFamicom,
                                          3};
    remember_controller_hardware(configuration, identity, hori);
    auto assignments = gamepad_assignments_for_game(configuration, {});
    assignments[0].enabled = false;
    assignments[3].gamepad_index = 17;
    configuration.game_gamepads[identity] = assignments;
    const auto config_path = fixture.root / "mapperbus.conf";
    REQUIRE(save_mapperbus_configuration_to_file(configuration, config_path));
    configuration = load_mapperbus_configuration_from_file(config_path);
    apply_controller_hardware(session.emulator(),
                              controller_hardware_for_game(configuration, identity));
    CHECK(controller_hardware(session.emulator()) == hori);
    const auto snapshot = session.emulator().save_state();
    const auto preferences = configuration.game_controllers;

    for (bool seven_zip : {false, true}) {
        const auto archive = fixture.root / (seven_zip ? "renamed.7z" : "renamed.zip");
        write_archive(
            archive, {{"other.nes", make_rom(17)}, {"folder/renamed.nes", bytes}}, seven_zip);
        REQUIRE(session.open_rom(archive.string(), "folder/renamed.nes"));
        CHECK(session.game_identity() == identity);
        CHECK(gamepad_assignments_for_game(configuration, session.game_identity()) == assignments);
        apply_controller_hardware(
            session.emulator(),
            controller_hardware_for_game(configuration, session.game_identity()));
        CHECK(controller_hardware(session.emulator()) == hori);
        session.reset();
        CHECK(controller_hardware(session.emulator()) == hori);

        REQUIRE(session.open_rom(archive.string(), "other.nes"));
        REQUIRE(session.game_identity() != identity);
        CHECK(gamepad_assignments_for_game(configuration, session.game_identity()) ==
              gamepad_assignments_for_game(configuration, {}));
        apply_controller_hardware(
            session.emulator(),
            controller_hardware_for_game(configuration, session.game_identity()));
        CHECK(controller_hardware(session.emulator()) == controller_hardware(configuration.input));
        const auto before_failure = session.emulator().save_state();
        REQUIRE_FALSE(session.open_rom(archive.string(), "missing.nes"));
        CHECK(session.emulator().save_state() == before_failure);

        REQUIRE(session.open_rom(raw.string()));
        apply_controller_hardware(session.emulator(), controller_hardware(configuration.input));
        REQUIRE(session.emulator().load_state(snapshot));
        CHECK(controller_hardware(session.emulator()) == hori);
        CHECK(configuration.game_controllers == preferences);
        CHECK(controller_hardware(configuration.input) == ControllerHardwareSettings{});
    }
}

TEST_CASE("Archives reject invalid media and preserve the active session", "[app][archive]") {
    ArchiveFixture fixture;
    EmulationSession session(std::make_unique<platform::NullVideo>(),
                             std::make_unique<platform::NullAudio>(),
                             std::make_unique<platform::NullInput>());
    const auto good = fixture.root / "good.zip";
    write_archive(good, {{"good.nes", make_rom()}});
    REQUIRE(session.open_rom(good.string()));
    session.set_paused(true);
    const auto before = session.emulator().save_state();
    const auto bad = fixture.root / "bad.zip";
    for (const auto& members : std::vector<std::vector<Member>>{{{"readme.txt", {}}},
                                                                {{"bad.nes", {1, 2, 3}}},
                                                                {{"link.nes", {}, true}},
                                                                {{"nested.zip", {}}}}) {
        write_archive(bad, members);
        CHECK_FALSE(session.open_rom(bad.string()));
        CHECK(session.current_rom_path() == good.string());
        CHECK(session.current_rom_member() == "good.nes");
        CHECK(session.paused());
        CHECK(session.emulator().save_state() == before);
    }
    REQUIRE(session.close_rom());
    CHECK(session.current_rom_member().empty());
}

TEST_CASE("Archives enforce ROM size, archive size, and entry limits", "[app][archive]") {
    ArchiveFixture fixture;
    const auto path = fixture.root / "large.zip";
    core::Emulator emulator;
    write_archive(path, {{"large.nes", std::vector<Byte>(core::kMaxRomBytes + 1)}});
    auto large = load_rom_source(emulator, path.string());
    REQUIRE_FALSE(large);
    CHECK(large.error().find("128 MiB") != std::string::npos);
    std::vector<Member> members;
    for (std::size_t index = 0; index <= kMaxArchiveEntries; ++index) {
        members.push_back({std::to_string(index) + ".txt", {}});
    }
    write_archive(path, members);
    auto crowded = list_archive_roms(path.string());
    REQUIRE_FALSE(crowded);
    CHECK(crowded.error().find("entry count") != std::string::npos);
    std::filesystem::resize_file(path, kMaxArchiveBytes + 1);
    CHECK_FALSE(load_rom_source(emulator, path.string()));
}

TEST_CASE("Archives reject encrypted data and corrupted checksums", "[app][archive]") {
    ArchiveFixture fixture;
    const auto path = fixture.root / "broken.zip";
    core::Emulator emulator;
    write_archive(path, {{"game.nes", make_rom()}}, false, true);
    CHECK_FALSE(load_rom_source(emulator, path.string()));
    write_archive(path, {{"game.nes", make_rom()}});
    auto bytes = core::read_binary_file_capped(path.string(), kMaxArchiveBytes, "test archive");
    REQUIRE(bytes);
    const std::vector<Byte> magic{'N', 'E', 'S', 0x1A};
    auto start = std::search(bytes->begin(), bytes->end(), magic.begin(), magic.end());
    REQUIRE(start != bytes->end());
    *(start + 17) ^= 0xFF;
    REQUIRE(core::write_binary_file_atomic(path.string(), *bytes, "test archive"));
    CHECK_FALSE(load_rom_source(emulator, path.string()));
    std::filesystem::resize_file(path, 10);
    CHECK_FALSE(load_rom_source(emulator, path.string()));
}

TEST_CASE("Archived battery saves are isolated by ROM content", "[app][archive]") {
    ArchiveFixture fixture;
    TestDataHome data_home(fixture.root);
    const auto path = fixture.root / "games.zip";
    const auto first = make_rom(11, true);
    const auto second = make_rom(22, true);
    write_archive(path, {{"../first.nes", first}, {"second.nes", second}});
    core::Emulator emulator;
    REQUIRE(load_rom_source(emulator, path.string(), "../first.nes"));
    emulator.reset();
    emulator.step_frame();
    REQUIRE(load_rom_source(emulator, path.string(), "second.nes"));
    emulator.reset();
    emulator.step_frame();
    REQUIRE(emulator.unload_cartridge());
    const auto directory = mapperbus_data_directory() / "battery";
    for (const auto& rom : {first, second}) {
        auto saved = core::read_binary_file_capped(
            (directory / (core::sha256_hex(core::rom_sha256(rom)) + ".sav")).string(),
            8192,
            "battery save");
        REQUIRE(saved);
        REQUIRE_FALSE(saved->empty());
        CHECK(saved->front() == rom[17]);
    }
    REQUIRE(load_rom_source(emulator, path.string(), "../first.nes"));
    CHECK(emulator.read_cpu(0x6000) == 11);
    CHECK_FALSE(std::filesystem::exists(fixture.root / "games.sav"));
    CHECK_FALSE(std::filesystem::exists(fixture.root / "first.nes"));
}

TEST_CASE("DCS source preparation loads raw and headered options with transactional failures",
          "[rom-source][dcs]") {
    ArchiveFixture fixture;
    const auto base = fixture.root / "base.nes";
    const auto option = fixture.root / "option.bin";
    const auto wrapped = fixture.root / "option.nes";
    const auto archive = fixture.root / "base.zip";
    const auto image = mapperbus::tests::make_dcs_base_rom();
    const std::vector<Byte> chip(0x4000U, 0x5AU);
    REQUIRE(core::write_binary_file_atomic(base.string(), image, "DCS base"));
    REQUIRE(core::write_binary_file_atomic(option.string(), chip, "DCS option"));
    std::vector<Byte> headered(16U + chip.size(), 0U);
    const std::array<Byte, 6U> header{'N', 'E', 'S', 0x1AU, 1U, 0U};
    std::ranges::copy(header, headered.begin());
    std::ranges::copy(chip, headered.begin() + 16U);
    REQUIRE(core::write_binary_file_atomic(wrapped.string(), headered, "DCS option"));
    write_archive(archive, {{"base.nes", image}});
    core::Emulator emulator;
    REQUIRE(load_rom_source(emulator, base.string(), {}, {}, fixture.root, {}, option.string()));
    emulator.reset();
    for (unsigned i = 0U; i < 3U; ++i)
        emulator.step_instruction();
    REQUIRE(emulator.read_cpu(0x8000U) == 0x5AU);
    const auto identity = emulator.content_hash();
    const auto before = emulator.save_state();
    REQUIRE_FALSE(load_rom_source(emulator,
                                  base.string(),
                                  {},
                                  {},
                                  fixture.root,
                                  {},
                                  (fixture.root / "missing.bin").string()));
    REQUIRE(emulator.save_state() == before);
    REQUIRE(core::write_binary_file_atomic(option.string(), std::vector<Byte>(1U), "bad option"));
    REQUIRE_FALSE(
        load_rom_source(emulator, base.string(), {}, {}, fixture.root, {}, option.string()));
    REQUIRE(emulator.save_state() == before);
    REQUIRE(load_rom_source(
        emulator, archive.string(), "base.nes", {}, fixture.root, {}, wrapped.string()));
    REQUIRE(emulator.content_hash() == identity);
    RomLoadRequest request;
    request.path = archive.string();
    request.member = "base.nes";
    request.dcs_option_path = wrapped.string();
    request.persistence_directory = fixture.root;
    request.state_storage.directory = fixture.root / "states";
    auto prepared = prepare_rom(request);
    REQUIRE(prepared);
    REQUIRE(prepared->emulator);
    REQUIRE(prepared->emulator->content_hash() == identity);
    for (unsigned i = 0U; i < 3U; ++i)
        prepared->emulator->step_instruction();
    REQUIRE(prepared->emulator->read_cpu(0x8000U) == 0x5AU);
    std::stop_source cancelled;
    cancelled.request_stop();
    REQUIRE_FALSE(prepare_rom(request, cancelled.get_token()));
    const auto ordinary = fixture.root / "ordinary.nes";
    REQUIRE(core::write_binary_file_atomic(ordinary.string(), make_rom(), "ordinary ROM"));
    REQUIRE_FALSE(
        load_rom_source(emulator, ordinary.string(), {}, {}, fixture.root, {}, wrapped.string()));
    REQUIRE(emulator.content_hash() == identity);
    headered[5U] = 1U;
    REQUIRE(core::write_binary_file_atomic(option.string(), headered, "CHR option"));
    REQUIRE_FALSE(read_dcs_option_rom(option.string()));
    std::vector<Byte> magic_chip(0x4000U, 0U);
    std::ranges::copy(header, magic_chip.begin()); // A raw ROM may start with NES magic.
    REQUIRE(core::write_binary_file_atomic(option.string(), magic_chip, "raw option"));
    auto raw = read_dcs_option_rom(option.string());
    REQUIRE(raw);
    REQUIRE(*raw == magic_chip);
}

TEST_CASE("Archived DCS pairs share the base cartridge battery file",
          "[rom-source][dcs][battery]") {
    ArchiveFixture fixture;
    auto image = mapperbus::tests::make_dcs_base_rom();
    image[6U] |= 2U;
    image[10U] = 0x70U; // 8 KiB NVRAM.
    const std::array<Byte, 8U> program = {0xA9U, 0x18U, 0x8DU, 0x00U, 0xF0U, 0x4CU, 0x05U, 0xE0U};
    std::ranges::copy(program, image.begin() + 16U + 0x1E000U);
    const auto option_path = fixture.root / "option.bin";
    const auto archive = fixture.root / "base.zip";
    const std::vector<Byte> option(0x4000U, 0x5AU);
    REQUIRE(core::write_binary_file_atomic(option_path.string(), option, "DCS option"));
    write_archive(archive, {{"base.nes", image}});
    auto base = core::Cartridge::from_data(image);
    REQUIRE(base);
    auto pair = core::Cartridge::from_data(image, {}, option);
    REQUIRE(pair);
    REQUIRE(base->content_hash() == pair->base_content_hash());
    REQUIRE(base->content_hash() != pair->content_hash());
    const auto directory = fixture.root / "battery";
    std::filesystem::create_directories(directory);
    const auto save = directory / (core::sha256_hex(base->content_hash()) + ".sav");
    const auto wrong = directory / (core::sha256_hex(pair->content_hash()) + ".sav");
    const std::vector<Byte> battery(0x2000U, 0x33U);
    REQUIRE(core::write_binary_file_atomic(save.string(), battery, "battery"));
    core::Emulator emulator;
    REQUIRE(load_rom_source(
        emulator, archive.string(), "base.nes", {}, fixture.root, {}, option_path.string()));
    emulator.reset();
    emulator.step_instruction();
    emulator.step_instruction();
    REQUIRE(emulator.read_cpu(0x6000U) == 0x33U);
    emulator.flush_battery_ram();
    auto persisted = core::read_binary_file_capped(save.string(), 0x2000U, "battery");
    REQUIRE(persisted);
    REQUIRE(*persisted == battery);
    REQUIRE_FALSE(std::filesystem::exists(wrong));
}

} // namespace mapperbus::app

namespace mapperbus::app {
TEST_CASE("FDS archive sources share disk identity, BIOS validation, and side controls",
          "[app][archive][fds]") {
    ArchiveFixture fixture;
    TestDataHome data_home(fixture.root);
    const auto disk = mapperbus::tests::make_fds_image(2);
    const auto bios = fixture.root / "bios.bin";
    const auto raw = fixture.root / "game.fds";
    REQUIRE(
        core::write_binary_file_atomic(bios.string(), mapperbus::tests::make_fds_bios(), "BIOS"));
    REQUIRE(core::write_binary_file_atomic(raw.string(), disk, "disk"));
    EmulationSession session(std::make_unique<platform::NullVideo>(),
                             std::make_unique<platform::NullAudio>(),
                             std::make_unique<platform::NullInput>());
    CHECK_FALSE(session.insert_disk_side(0));
    CHECK_FALSE(session.open_rom(raw.string()));
    session.set_fds_bios_path(bios.string());
    REQUIRE(session.open_rom(raw.string()));
    const auto identity = session.emulator().content_hash();
    MapperBusConfiguration configuration;
    const ControllerHardwareSettings rf{core::ControllerMode::Standard,
                                        core::ControllerWiring::RfFamicom,
                                        core::ControllerTiming::RfFamicom,
                                        1};
    remember_controller_hardware(configuration, session.game_identity(), rf);
    REQUIRE(session.insert_disk_side(1));
    CHECK(session.emulator().fds().current_side() == 1);
    REQUIRE(session.eject_disk());
    CHECK(session.emulator().fds().current_side() == -1);
    REQUIRE(session.insert_disk_side(0));
    CHECK_FALSE(session.insert_disk_side(2));
    REQUIRE(session.set_disk_write_protected(true));
    CHECK(session.emulator().fds().write_protected());
    StateStorageSettings settings;
    settings.directory = fixture.root / "states";
    session.set_state_storage(settings);
    REQUIRE(session.save_state());
    for (bool seven_zip : {false, true}) {
        const auto path = fixture.root / (seven_zip ? "game.7z" : "game.zip");
        write_archive(path, {{"Game.FDS", mapperbus::tests::make_fds_image(2, true)}}, seven_zip);
        REQUIRE(session.open_rom(path.string()));
        CHECK(session.current_rom_member() == "Game.FDS");
        CHECK(session.emulator().content_hash() == identity);
        apply_controller_hardware(
            session.emulator(),
            controller_hardware_for_game(configuration, session.game_identity()));
        CHECK(controller_hardware(session.emulator()) == rf);
        REQUIRE(session.load_state());
    }
    const auto before = session.emulator().save_state();
    session.set_fds_bios_path((fixture.root / "missing.bin").string());
    CHECK_FALSE(session.open_rom(raw.string()));
    CHECK(session.emulator().save_state() == before);
    REQUIRE(session.close_rom());
    CHECK_FALSE(session.emulator().fds().is_loaded());
}
} // namespace mapperbus::app

namespace mapperbus::app {
TEST_CASE("Mixed NES and FDS archives select exact members and retain active FDS on failure",
          "[app][archive][fds]") {
    ArchiveFixture fixture;
    const auto storage = fixture.root / "isolated-data";
    const auto bios = storage / "bios" / "disksys.rom";
    std::filesystem::create_directories(bios.parent_path());
    REQUIRE(
        core::write_binary_file_atomic(bios.string(), mapperbus::tests::make_fds_bios(), "BIOS"));
    const auto disk = mapperbus::tests::make_fds_image(2);
    const auto cartridge = make_rom(22, true);
    const std::string disk_member = "../" + fixture.root.filename().string() + "-not-extracted.FDS";
    for (const bool seven_zip : {false, true}) {
        const auto path = fixture.root / (seven_zip ? "mixed.7z" : "mixed.zip");
        write_archive(path,
                      {{.name = "readme.txt", .bytes = {}},
                       {.name = disk_member, .bytes = disk},
                       {.name = "second.fds", .bytes = mapperbus::tests::make_fds_image()},
                       {.name = "Cart.NES", .bytes = cartridge},
                       {.name = "broken.fds", .bytes = {1, 2, 3}}},
                      seven_zip);
        auto members = list_archive_roms(path.string());
        REQUIRE(members);
        CHECK(*members ==
              std::vector<std::string>{disk_member, "second.fds", "Cart.NES", "broken.fds"});
        core::Emulator emulator;
        // The explicit root also supplies the default BIOS location, without
        // changing HOME or any process-wide application-data environment.
        auto selected = load_rom_source(emulator, path.string(), disk_member, {}, storage);
        REQUIRE(selected);
        CHECK(*selected == disk_member);
        emulator.reset();
        for (int frame = 0; frame < 30; ++frame)
            emulator.step_frame();
        REQUIRE(emulator.read_cpu(0x6000) == 1); // synthetic BIOS really ran
        emulator.fds().insert_side(1);
        const auto state = emulator.save_state();
        const auto identity = emulator.content_hash();
        const auto unchanged = [&] {
            CHECK(emulator.is_fds());
            CHECK(emulator.content_hash() == identity);
            CHECK(emulator.fds().current_side() == 1);
            CHECK(emulator.save_state() == state);
        };
        auto ambiguous = load_rom_source(emulator, path.string(), {}, {}, storage);
        REQUIRE_FALSE(ambiguous);
        CHECK(ambiguous.error().find("--entry") != std::string::npos);
        CHECK(ambiguous.error().find(disk_member) != std::string::npos);
        CHECK(ambiguous.error().find("Cart.NES") != std::string::npos);
        unchanged();
        for (const auto* bad_member : {"missing.fds", "cart.nes", "readme.txt", "broken.fds"}) {
            INFO(bad_member);
            REQUIRE_FALSE(load_rom_source(emulator, path.string(), bad_member, {}, storage));
            unchanged();
        }
        REQUIRE_FALSE(load_rom_source(emulator,
                                      path.string(),
                                      disk_member,
                                      (fixture.root / "missing-bios.bin").string(),
                                      storage));
        unchanged();
        const auto bad_bios = fixture.root / "short-bios.bin";
        REQUIRE(core::write_binary_file_atomic(
            bad_bios.string(), std::vector<core::Byte>(8191), "short BIOS"));
        REQUIRE_FALSE(
            load_rom_source(emulator, path.string(), disk_member, bad_bios.string(), storage));
        unchanged();
        const auto blocked = fixture.root / "not-a-directory";
        REQUIRE(core::write_binary_file_atomic(
            blocked.string(), std::vector<core::Byte>{1, 2, 3}, "blocked storage"));
        REQUIRE_FALSE(
            load_rom_source(emulator, path.string(), disk_member, bios.string(), blocked));
        unchanged();
        const auto damaged = fixture.root / (seven_zip ? "damaged.7z" : "damaged.zip");
        auto encoded =
            core::read_binary_file_capped(path.string(), kMaxArchiveBytes, "archive fixture");
        REQUIRE(encoded);
        if (seven_zip) {
            encoded->resize(encoded->size() / 2);
        } else {
            // ZIP entries use store mode. Alter a disk-info byte which is
            // otherwise legal FDS data, leaving the container CRC incorrect.
            const auto marker =
                std::search(encoded->begin(), encoded->end(), disk.begin(), disk.begin() + 16);
            REQUIRE(marker != encoded->end());
            *(marker + 16) ^= 1U;
        }
        REQUIRE(core::write_binary_file_atomic(damaged.string(), *encoded, "damaged archive"));
        REQUIRE_FALSE(load_rom_source(emulator, damaged.string(), disk_member, {}, storage));
        unchanged();
        CHECK_FALSE(std::filesystem::exists(fixture.root.parent_path() /
                                            std::filesystem::path(disk_member).filename()));
        // Switching from the FDS to a NES member ignores BIOS policy and puts
        // battery data under the same explicit, isolated persistence root.
        REQUIRE(load_rom_source(emulator, path.string(), "Cart.NES", "missing-bios.bin", storage));
        CHECK_FALSE(emulator.is_fds());
        emulator.reset();
        emulator.step_frame();
        REQUIRE(emulator.unload_cartridge());
        auto battery = core::read_binary_file_capped(
            (storage / "battery" / (core::sha256_hex(core::rom_sha256(cartridge)) + ".sav"))
                .string(),
            8192,
            "isolated battery");
        REQUIRE(battery);
        REQUIRE_FALSE(battery->empty());
        CHECK(battery->front() == 22);
        CHECK_FALSE(std::filesystem::exists(fixture.root / "mixed.sav"));
    }
}
namespace {
// A controlled stand-in for a file operation that cannot be interrupted by the OS.
// Cleanup always releases it, including when an assertion fails.
struct BlockedRomReads {
    std::mutex mutex;
    std::condition_variable changed;
    bool released = false;
    int entered = 0;
    int finished = 0;

    core::Result<PreparedRom> read(const RomLoadRequest& request) {
        if (request.path == "ready") {
            PreparedRom result;
            result.path = request.path;
            return result;
        }
        std::unique_lock lock(mutex);
        ++entered;
        changed.notify_all();
        changed.wait(lock, [this] { return released; });
        ++finished;
        changed.notify_all();
        PreparedRom result;
        result.path = request.path;
        return result;
    }
    bool wait_entered(int count) {
        std::unique_lock lock(mutex);
        return changed.wait_for(
            lock, std::chrono::seconds(5), [this, count] { return entered >= count; });
    }
    void release() {
        const std::lock_guard lock(mutex);
        released = true;
        changed.notify_all();
    }
};
struct ReleaseReads {
    std::shared_ptr<BlockedRomReads> reads;
    ~ReleaseReads() {
        reads->release();
    }
};
core::Result<PreparedRom> wait_for_rom(AsyncRomLoader& loader) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        if (auto result = loader.poll())
            return std::move(*result);
        std::this_thread::yield();
    }
    return std::unexpected("Timed out waiting for ROM job");
}
} // namespace

TEST_CASE("Blocked ROM reads can be cancelled without waiting or accepting late results",
          "[rom-source][async]") {
    auto reads = std::make_shared<BlockedRomReads>();
    const ReleaseReads cleanup{reads};
    AsyncRomLoader loader([reads](const auto& request) { return reads->read(request); });
    RomLoadRequest blocked;
    blocked.path = "blocked";
    REQUIRE(loader.start(blocked));
    REQUIRE(reads->wait_entered(1));
    CHECK(loader.phase() == AsyncRomLoader::Phase::Loading);
    REQUIRE(loader.cancel());
    CHECK(loader.phase() == AsyncRomLoader::Phase::Idle);
    CHECK_FALSE(loader.poll());
    RomLoadRequest ready;
    ready.path = "ready";
    REQUIRE(loader.start(ready));
    auto result = wait_for_rom(loader);
    REQUIRE(result);
    CHECK(result->path == "ready");
    reads->release();
    CHECK_FALSE(loader.poll());
}

TEST_CASE("Abandoned ROM reads are bounded and loader destruction never joins them",
          "[rom-source][async]") {
    auto reads = std::make_shared<BlockedRomReads>();
    const ReleaseReads cleanup{reads};
    auto loader = std::make_unique<AsyncRomLoader>(
        [reads](const auto& request) { return reads->read(request); });
    RomLoadRequest request;
    request.path = "blocked";
    for (int i = 1; i <= 4; ++i) {
        REQUIRE(loader->start(request));
        REQUIRE(reads->wait_entered(i));
        REQUIRE(loader->cancel());
    }
    CHECK_FALSE(loader->start(request));
    loader.reset();
    // This line is reached while every reader is still blocked.
    const std::lock_guard lock(reads->mutex);
    CHECK(reads->finished == 0);
}

TEST_CASE("Background preparation reads persistence but never writes discarded media",
          "[rom-source][async]") {
    ArchiveFixture fixture;
    const auto path = fixture.root / "battery.nes";
    const auto save = fixture.root / "battery.sav";
    REQUIRE(core::write_binary_file_atomic(path.string(), make_rom(42, true), "ROM"));
    const std::vector<Byte> original(8192, 73);
    REQUIRE(core::write_binary_file_atomic(save.string(), original, "battery"));
    RomLoadRequest request;
    request.path = path.string();
    request.state_storage.directory = fixture.root / "states";
    request.cartridge_options.run_ahead = true;
    auto prepared = prepare_rom(request);
    REQUIRE(prepared);
    REQUIRE(prepared->emulator);
    REQUIRE(prepared->prediction);
    REQUIRE(prepared->prediction->load_state(prepared->emulator->save_state()));
    prepared->prediction->step_frame();
    CHECK(prepared->prediction->read_cpu(0x6000) == 42);
    prepared->prediction.reset();
    CHECK(prepared->emulator->read_cpu(0x6000) == 73);
    prepared->emulator->step_frame();
    CHECK(prepared->emulator->read_cpu(0x6000) == 42);
    prepared->emulator.reset();
    auto persisted = core::read_binary_file_capped(save.string(), 8192, "battery");
    REQUIRE(persisted);
    CHECK(*persisted == original);
    std::filesystem::remove(save);
    prepared = prepare_rom(request);
    REQUIRE(prepared);
    prepared->emulator.reset();
    CHECK_FALSE(std::filesystem::exists(save));
}

TEST_CASE("Async replacement saves outgoing RAM before reopening and resumes the session",
          "[rom-source][async]") {
    ArchiveFixture fixture;
    const auto path = fixture.root / "reopen.nes";
    REQUIRE(core::write_binary_file_atomic(path.string(), make_rom(91, true), "ROM"));
    EmulationSession session(std::make_unique<platform::NullVideo>(),
                             std::make_unique<platform::NullAudio>(),
                             std::make_unique<platform::NullInput>());
    StateStorageSettings settings;
    settings.directory = fixture.root / "states";
    session.set_state_storage(settings);
    REQUIRE(session.open_rom(path.string()));
    session.emulator().step_frame();
    session.set_paused(true);
    const auto before = session.emulator().save_state();
    const auto identity = session.game_identity();
    AsyncRomLoader loader;
    REQUIRE(session.start_rom_save(loader));
    CHECK_FALSE(loader.cancel());
    REQUIRE(wait_for_rom(loader));
    session.finish_background_persistence({});
    CHECK(session.emulator().save_state() == before);
    RomLoadRequest request;
    request.path = (fixture.root / "missing.nes").string();
    REQUIRE(loader.start(request));
    CHECK_FALSE(wait_for_rom(loader));
    CHECK(session.game_identity() == identity);
    CHECK(session.emulator().save_state() == before);
    CHECK(session.paused());
    request.path = path.string();
    request.state_storage = settings;
    REQUIRE(loader.start(request));
    auto prepared = wait_for_rom(loader);
    REQUIRE(prepared);
    CHECK(prepared->emulator->read_cpu(0x6000) == 91);
    const auto directory = prepared->state_directory;
    session.adopt_rom(std::move(*prepared));
    CHECK(session.emulator().read_cpu(0x6000) == 91);
    CHECK(session.running());
    CHECK_FALSE(session.paused());
    CHECK(session.state_directory() == directory);
}

TEST_CASE("Outgoing persistence failure leaves the paused machine available",
          "[rom-source][async]") {
    ArchiveFixture fixture;
    auto current = std::make_shared<core::Emulator>();
    auto cartridge = core::Cartridge::from_data(make_rom(66, true));
    REQUIRE(cartridge);
    // A directory cannot be replaced by a battery file on any supported OS.
    const auto blocked = fixture.root / "blocked.sav";
    REQUIRE(current->load_cartridge(std::move(*cartridge), blocked.string()));
    std::filesystem::create_directory(blocked);
    current->reset();
    current->step_frame();
    const auto before = current->save_state();
    AsyncRomLoader loader;
    REQUIRE(loader.save_current(current));
    auto result = wait_for_rom(loader);
    REQUIRE_FALSE(result);
    CHECK(result.error().find("Cannot save the current game") != std::string::npos);
    CHECK(current->save_state() == before);
    CHECK(current->read_cpu(0x6000) == 66);
    current->set_persistence_enabled(false);
}

TEST_CASE("Background ROM preparation reports missing inaccessible and invalid media",
          "[rom-source][async]") {
    ArchiveFixture fixture;
    AsyncRomLoader loader;
    RomLoadRequest request;
    request.path = (fixture.root / "missing.nes").string();
    REQUIRE(loader.start(request));
    CHECK_FALSE(wait_for_rom(loader));
    request.path = fixture.root.string();
    REQUIRE(loader.start(request));
    CHECK_FALSE(wait_for_rom(loader));
    const auto invalid = fixture.root / "invalid.nes";
    REQUIRE(core::write_binary_file_atomic(invalid.string(), std::vector<Byte>{1, 2, 3}, "ROM"));
    request.path = invalid.string();
    REQUIRE(loader.start(request));
    CHECK_FALSE(wait_for_rom(loader));
    // Reading a directory also exercises regular-file validation without relying
    // on user-specific privileges or an OS permission prompt.
    CHECK_FALSE(core::read_binary_file_capped(fixture.root.string(), 64, "ROM"));
#ifndef _WIN32
    const auto unreadable = fixture.root / "unreadable.nes";
    REQUIRE(core::write_binary_file_atomic(unreadable.string(), make_rom(), "ROM"));
    std::filesystem::permissions(unreadable, std::filesystem::perms::none);
    const std::ifstream probe(unreadable, std::ios::binary);
    if (!probe) {
        request.path = unreadable.string();
        REQUIRE(loader.start(request));
        CHECK_FALSE(wait_for_rom(loader));
    } else {
        WARN("Unreadable regular-file check requires an unprivileged test process");
    }
    std::filesystem::permissions(unreadable, std::filesystem::perms::owner_all);
#endif
}

TEST_CASE("Async archive discovery returns a choice before loading an exact member",
          "[rom-source][async]") {
    ArchiveFixture fixture;
    const auto archive = fixture.root / "choice.zip";
    write_archive(archive, {Member{"one.nes", make_rom(1)}, Member{"two.nes", make_rom(2)}});
    RomLoadRequest request;
    request.path = archive.string();
    request.state_storage.directory = fixture.root / "states";
    AsyncRomLoader loader;
    REQUIRE(loader.start(request));
    auto listed = wait_for_rom(loader);
    REQUIRE(listed);
    CHECK_FALSE(listed->emulator);
    REQUIRE(listed->members.size() == 2);
    request.member = "two.nes";
    request.cartridge_options.run_ahead = true;
    REQUIRE(loader.start(request));
    auto loaded = wait_for_rom(loader);
    REQUIRE(loaded);
    REQUIRE(loaded->emulator);
    REQUIRE(loaded->prediction);
    CHECK(loaded->prediction->content_hash() == loaded->emulator->content_hash());
    CHECK(loaded->member == "two.nes");
    loaded->emulator->step_frame();
    CHECK(loaded->emulator->read_cpu(0x6000) == 2);
}

TEST_CASE("Async FDS preparation validates BIOS and restores disk overlays",
          "[rom-source][async][fds]") {
    ArchiveFixture fixture;
    const auto disk = mapperbus::tests::make_fds_image(2);
    const auto path = fixture.root / "disk.zip";
    const auto bios = fixture.root / "bios.bin";
    write_archive(path, {{"game.fds", disk}});
    REQUIRE(
        core::write_binary_file_atomic(bios.string(), mapperbus::tests::make_fds_bios(), "BIOS"));
    RomLoadRequest request;
    request.path = path.string();
    request.fds_bios_path = bios.string();
    request.persistence_directory = fixture.root / "data";
    request.state_storage.directory = fixture.root / "states";
    request.cartridge_options.run_ahead = true;
    const auto identity = core::rom_sha256(disk);
    const auto save =
        request.persistence_directory / "fds" / (core::sha256_hex(identity) + ".fds-save");
    std::filesystem::create_directories(save.parent_path());
    auto changed = disk;
    changed[75] = 42;
    const auto digest = core::rom_sha256(changed);
    std::vector<Byte> overlay{'M', 'B', 'F', 'D', 1, 0, 0, 0};
    overlay.insert(overlay.end(), identity.begin(), identity.end());
    overlay.insert(overlay.end(), digest.begin(), digest.end());
    overlay.insert(overlay.end(), changed.begin(), changed.end());
    REQUIRE(core::write_binary_file_atomic(save.string(), overlay, "disk save"));
    AsyncRomLoader loader;
    REQUIRE(loader.start(request));
    auto prepared = wait_for_rom(loader);
    REQUIRE(prepared);
    REQUIRE(prepared->emulator);
    CHECK_FALSE(prepared->prediction);
    CHECK(prepared->emulator->is_fds());
    CHECK(prepared->emulator->fds().side_count() == 2);
    CHECK(prepared->emulator->fds().disk_image()[75] == 42);
    prepared->emulator.reset();
    auto persisted = core::read_binary_file_capped(save.string(), overlay.size(), "disk save");
    REQUIRE(persisted);
    CHECK(*persisted == overlay);
    request.fds_bios_path = (fixture.root / "missing.bin").string();
    REQUIRE(loader.start(request));
    CHECK_FALSE(wait_for_rom(loader));
}

namespace {
std::vector<Byte> large_cancel_rom() {
    auto data = make_rom(17);
    data.resize(16 + 512 * 1024, 0xEA);
    data[4] = 32;
    return data;
}
struct ArchiveCheckpointGate {
    ArchiveReadPhase phase = ArchiveReadPhase::Data;
    std::mutex mutex;
    std::condition_variable changed;
    bool entered = false;
    bool released = false;
    bool finished = false;
    std::string error;
    std::size_t bytes = 0;
    void observe(ArchiveReadProgress progress) {
        if (progress.phase != phase || (phase == ArchiveReadPhase::Data && progress.bytes == 0) ||
            (phase == ArchiveReadPhase::Header && progress.entries == 0))
            return;
        std::unique_lock lock(mutex);
        if (entered)
            return;
        entered = true;
        bytes = progress.bytes;
        changed.notify_all();
        changed.wait(lock, [this] { return released; });
    }
    using Flag = bool ArchiveCheckpointGate::*;
    bool wait(Flag flag) {
        std::unique_lock lock(mutex);
        return changed.wait_for(
            lock, std::chrono::seconds(5), [this, flag] { return this->*flag; });
    }
    void finish(std::string result_error) {
        const std::lock_guard lock(mutex);
        error = std::move(result_error);
        finished = true;
        changed.notify_all();
    }
    void release() {
        const std::lock_guard lock(mutex);
        released = true;
        changed.notify_all();
    }
};
struct ReleaseArchiveCheckpoint {
    std::shared_ptr<ArchiveCheckpointGate> gate;
    ~ReleaseArchiveCheckpoint() {
        gate->release();
    }
};
core::Result<void> start_after_cleanup(AsyncRomLoader& loader, const RomLoadRequest& request) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        auto result = loader.start(request);
        if (result || result.error().find("still waiting") == std::string::npos)
            return result;
        std::this_thread::yield(); // A finished worker may still be releasing its permit.
    }
    return std::unexpected("Cancelled archive workers did not release capacity");
}
} // namespace

TEST_CASE("Archive cancellation checks scan and decoded-data boundaries without changing media",
          "[rom-source][archive][cancel]") {
    ArchiveFixture fixture;
    const auto large = large_cancel_rom();
    for (const bool seven_zip : {false, true}) {
        INFO((seven_zip ? "7z" : "deflated ZIP"));
        const auto path = fixture.root / (seven_zip ? "cancel.7z" : "cancel.zip");
        write_archive(path,
                      {{"readme.txt", std::vector<Byte>(100000, 7)},
                       {"game.nes", large},
                       {"tail.nes", make_rom()}},
                      seven_zip,
                      false,
                      true);
        auto original = core::read_binary_file_capped(path.string(), kMaxArchiveBytes, "archive");
        REQUIRE(original);
        core::Emulator current;
        auto old = core::Cartridge::from_data(make_rom(99));
        REQUIRE(old);
        REQUIRE(current.load_cartridge(std::move(*old), ""));
        current.reset();
        current.step_frame();
        const auto snapshot = current.save_state();
        const auto identity = current.content_hash();
        for (auto phase : {ArchiveReadPhase::Header,
                           ArchiveReadPhase::Skip,
                           ArchiveReadPhase::Data,
                           ArchiveReadPhase::Close}) {
            INFO(static_cast<int>(phase));
            std::stop_source stop;
            bool reached = false;
            std::size_t bytes = 0;
            RomReadControl control{
                stop.get_token(), [&](ArchiveReadProgress progress) {
                    if (progress.phase == phase &&
                        (phase != ArchiveReadPhase::Header || progress.entries > 0) &&
                        (phase != ArchiveReadPhase::Data || progress.bytes > 0)) {
                        reached = true;
                        bytes = progress.bytes;
                        stop.request_stop();
                    }
                }};
            if (phase == ArchiveReadPhase::Header || phase == ArchiveReadPhase::Skip) {
                auto result = list_archive_roms(path.string(), control);
                REQUIRE_FALSE(result);
                CHECK(result.error() == kRomLoadCancelled);
            } else {
                auto result = load_rom_source(
                    current, path.string(), "game.nes", {}, fixture.root / "data", control);
                REQUIRE_FALSE(result);
                CHECK(result.error() == kRomLoadCancelled);
            }
            REQUIRE(reached);
            if (phase == ArchiveReadPhase::Data) {
                CHECK(bytes > 0);
                CHECK(bytes < large.size());
            }
            CHECK(current.content_hash() == identity);
            CHECK(current.save_state() == snapshot);
        }
        auto retained = core::read_binary_file_capped(path.string(), kMaxArchiveBytes, "archive");
        REQUIRE(retained);
        CHECK(*retained == *original);
        CHECK_FALSE(std::filesystem::exists(fixture.root / "data"));
    }
}

TEST_CASE("A pre-cancelled ROM job does no source access or archive observer work",
          "[rom-source][cancel]") {
    std::stop_source stop;
    stop.request_stop();
    bool observed = false;
    const RomReadControl control{stop.get_token(), [&](auto) { observed = true; }};
    auto listed = list_archive_roms("missing.zip", control);
    REQUIRE_FALSE(listed);
    CHECK(listed.error() == kRomLoadCancelled);
    core::Emulator current;
    auto loaded = load_rom_source(current, "missing.nes", {}, {}, {}, control);
    REQUIRE_FALSE(loaded);
    CHECK(loaded.error() == kRomLoadCancelled);
    RomLoadRequest request;
    request.path = "missing.7z";
    auto prepared = prepare_rom(request, stop.get_token());
    REQUIRE_FALSE(prepared);
    CHECK(prepared.error() == kRomLoadCancelled);
    CHECK_FALSE(observed);
}

TEST_CASE("Repeated archive Cancel signals real decoding workers and recovers their capacity",
          "[rom-source][archive][async][cancel]") {
    ArchiveFixture fixture;
    const auto large = large_cancel_rom();
    const auto small = fixture.root / "ready.nes";
    REQUIRE(core::write_binary_file_atomic(small.string(), make_rom(42), "ROM"));
    core::Emulator current;
    REQUIRE(current.load_cartridge(small.string()));
    current.reset();
    current.step_frame();
    const auto before = current.save_state();
    using Gates = std::map<std::string, std::shared_ptr<ArchiveCheckpointGate>>;
    auto gates = std::make_shared<Gates>();
    for (int cycle = 0; cycle < 8; ++cycle) {
        const bool seven_zip = cycle % 2 != 0;
        const auto path =
            fixture.root / ("repeat-" + std::to_string(cycle) + (seven_zip ? ".7z" : ".zip"));
        write_archive(path, {{"game.nes", large}}, seven_zip, false, true);
        gates->emplace(path.string(), std::make_shared<ArchiveCheckpointGate>());
    }
    struct ReleasePool {
        std::shared_ptr<Gates> gates;
        ~ReleasePool() {
            for (const auto& [path, gate] : *gates) {
                (void)path;
                gate->release();
            }
        }
    } cleanup{gates};
    // The map is immutable while workers run. Record the real prepare result
    // before it is discarded, without invoking any frontend callback.
    AsyncRomLoader loader(
        AsyncRomLoader::CancellablePrepare{[gates](const auto& request, std::stop_token stop) {
            auto result = prepare_rom(request, stop);
            if (auto found = gates->find(request.path); found != gates->end())
                found->second->finish(result ? "unexpected success" : result.error());
            return result;
        }});
    for (const auto& [path, gate] : *gates) {
        RomLoadRequest request;
        request.path = path;
        request.member = "game.nes";
        request.state_storage.directory = fixture.root / "states";
        request.archive_observer = [gate](auto progress) { gate->observe(progress); };
        REQUIRE(start_after_cleanup(loader, request));
        REQUIRE(gate->wait(&ArchiveCheckpointGate::entered));
        REQUIRE(loader.cancel());
        CHECK(loader.phase() == AsyncRomLoader::Phase::Idle);
        CHECK_FALSE(loader.poll());
        gate->release();
        REQUIRE(gate->wait(&ArchiveCheckpointGate::finished));
        CHECK(gate->error == kRomLoadCancelled);
        CHECK(gate->bytes > 0);
        CHECK(gate->bytes < large.size());
        CHECK(current.save_state() == before);
    }
    // Repetition beyond the four-job cap and a fresh successful load prove
    // cancelled decoding returns worker permits without publishing old media.
    RomLoadRequest ready;
    ready.path = small.string();
    ready.state_storage.directory = fixture.root / "states";
    REQUIRE(start_after_cleanup(loader, ready));
    auto completed = wait_for_rom(loader);
    REQUIRE(completed);
    REQUIRE(completed->emulator);
    completed->emulator->step_frame();
    CHECK(completed->emulator->read_cpu(0x6000) == 42);
    CHECK(current.save_state() == before);
}

TEST_CASE("Destroying an archive loader requests cooperative stop without joining its reader",
          "[rom-source][archive][async][cancel]") {
    ArchiveFixture fixture;
    const auto path = fixture.root / "retired.7z";
    write_archive(path, {{"game.nes", large_cancel_rom()}}, true);
    auto gate = std::make_shared<ArchiveCheckpointGate>();
    const ReleaseArchiveCheckpoint cleanup{gate};
    {
        AsyncRomLoader loader(
            AsyncRomLoader::CancellablePrepare{[gate](const auto& request, std::stop_token stop) {
                auto result = prepare_rom(request, stop);
                gate->finish(result ? "unexpected success" : result.error());
                return result;
            }});
        RomLoadRequest request;
        request.path = path.string();
        request.member = "game.nes";
        request.archive_observer = [gate](auto progress) { gate->observe(progress); };
        REQUIRE(loader.start(request));
        REQUIRE(gate->wait(&ArchiveCheckpointGate::entered));
    }
    gate->release();
    REQUIRE(gate->wait(&ArchiveCheckpointGate::finished));
    CHECK(gate->error == kRomLoadCancelled);
}

TEST_CASE("Retiring a noncancellable writer does not request its stop token",
          "[rom-source][async][cancel]") {
    auto gate = std::make_shared<ArchiveCheckpointGate>();
    const ReleaseArchiveCheckpoint cleanup{gate};
    auto stopped = std::make_shared<bool>(true);
    {
        BackgroundTask<void> writer;
        REQUIRE(writer.start(
            [gate, stopped](std::stop_token stop) -> core::Result<void> {
                gate->observe({ArchiveReadPhase::Data, 1, 1});
                *stopped = stop.stop_requested();
                gate->finish({});
                return {};
            },
            false));
        REQUIRE(gate->wait(&ArchiveCheckpointGate::entered));
        CHECK_FALSE(writer.cancel());
    }
    gate->release();
    REQUIRE(gate->wait(&ArchiveCheckpointGate::finished));
    CHECK_FALSE(*stopped);
}

TEST_CASE("Archive progress reports real scan and decode checkpoints for NES and FDS",
          "[rom-source][archive][async][progress]") {
    ArchiveFixture fixture;
    const auto bios = fixture.root / "bios.bin";
    REQUIRE(
        core::write_binary_file_atomic(bios.string(), mapperbus::tests::make_fds_bios(), "BIOS"));
    auto padded_rom = make_rom();
    padded_rom.resize(128 * 1024, 0); // Valid NROM with padding beyond one decoder chunk.
    for (bool seven_zip : {false, true}) {
        for (bool fds : {false, true}) {
            INFO((seven_zip ? "7z" : "deflated ZIP"));
            INFO(fds);
            const auto bytes = fds ? mapperbus::tests::make_fds_image(2) : padded_rom;
            const std::string member = fds ? "game.fds" : "game.nes";
            const auto path = fixture.root / (seven_zip ? "progress.7z" : "progress.zip");
            write_archive(
                path, {{"readme.txt", {1, 2, 3}}, {member, bytes}}, seven_zip, false, true);
            for (auto phase :
                 {ArchiveReadPhase::Header, ArchiveReadPhase::Data, ArchiveReadPhase::Close}) {
                INFO(static_cast<int>(phase));
                auto gate = std::make_shared<ArchiveCheckpointGate>();
                gate->phase = phase;
                const ReleaseArchiveCheckpoint cleanup{gate};
                AsyncRomLoader loader;
                CHECK_FALSE(loader.archive_progress());
                RomLoadRequest request;
                request.path = path.string();
                // Exercise automatic member scanning as well as exact-member decoding.
                request.member = phase == ArchiveReadPhase::Header ? "" : member;
                request.fds_bios_path = bios.string();
                request.persistence_directory = fixture.root / "data";
                request.state_storage.directory = fixture.root / "states";
                request.archive_observer = [gate](auto update) { gate->observe(update); };
                REQUIRE(loader.start(request));
                REQUIRE(gate->wait(&ArchiveCheckpointGate::entered));
                auto progress = loader.archive_progress();
                REQUIRE(progress);
                CHECK(progress->phase == phase);
                CHECK(progress->entries > 0);
                if (phase == ArchiveReadPhase::Data) {
                    CHECK(progress->bytes == 65536);
                    CHECK(progress->bytes < bytes.size());
                } else if (phase == ArchiveReadPhase::Close) {
                    CHECK(progress->bytes == bytes.size());
                } else {
                    CHECK(progress->bytes == 0);
                }
                // A rejected duplicate start must not clear the active snapshot.
                CHECK_FALSE(loader.start(request));
                REQUIRE(loader.archive_progress());
                CHECK(loader.archive_progress()->phase == phase);
                gate->release();
                auto result = wait_for_rom(loader);
                REQUIRE(result);
                REQUIRE(result->emulator);
                CHECK(result->emulator->is_fds() == fds);
                CHECK(result->member == member);
                CHECK_FALSE(loader.archive_progress());
                CHECK(loader.phase() == AsyncRomLoader::Phase::Idle);
            }
        }
    }
}

TEST_CASE("Cancelled archive progress cannot overwrite a newer job or survive failure",
          "[rom-source][archive][async][progress]") {
    ArchiveFixture fixture;
    const auto old_path = fixture.root / "old.zip";
    const auto new_path = fixture.root / "new.zip";
    auto padded_rom = make_rom();
    padded_rom.resize(128 * 1024, 0);
    write_archive(old_path, {{"game.nes", padded_rom}}, false, false, true);
    write_archive(new_path, {{"readme.txt", {}}, {"game.nes", make_rom()}});
    auto old_gate = std::make_shared<ArchiveCheckpointGate>();
    auto new_gate = std::make_shared<ArchiveCheckpointGate>();
    new_gate->phase = ArchiveReadPhase::Header;
    const ReleaseArchiveCheckpoint release_old{old_gate};
    const ReleaseArchiveCheckpoint release_new{new_gate};
    AsyncRomLoader loader(AsyncRomLoader::CancellablePrepare{
        [old_gate, old_path](const auto& request, std::stop_token stop) {
            auto result = prepare_rom(request, stop);
            if (request.path == old_path.string()) {
                // Even a misbehaving injected reader can only write its own mailbox.
                request.archive_observer({ArchiveReadPhase::Close, 999, 777});
                old_gate->finish(result ? "unexpected success" : result.error());
            }
            return result;
        }});
    RomLoadRequest request;
    request.path = old_path.string();
    request.member = "game.nes";
    request.state_storage.directory = fixture.root / "states";
    request.archive_observer = [old_gate](auto update) { old_gate->observe(update); };
    REQUIRE(loader.start(request));
    REQUIRE(old_gate->wait(&ArchiveCheckpointGate::entered));
    REQUIRE(loader.archive_progress());
    CHECK(loader.archive_progress()->phase == ArchiveReadPhase::Data);
    REQUIRE(loader.cancel());
    CHECK_FALSE(loader.archive_progress());
    request.path = new_path.string();
    request.archive_observer = [new_gate](auto update) { new_gate->observe(update); };
    REQUIRE(loader.start(request));
    REQUIRE(new_gate->wait(&ArchiveCheckpointGate::entered));
    old_gate->release();
    REQUIRE(old_gate->wait(&ArchiveCheckpointGate::finished));
    CHECK(old_gate->error == kRomLoadCancelled);
    auto progress = loader.archive_progress();
    REQUIRE(progress);
    CHECK(progress->phase == ArchiveReadPhase::Header);
    CHECK(progress->entries == 1);
    CHECK(progress->bytes == 0);
    new_gate->release();
    REQUIRE(wait_for_rom(loader));
    CHECK_FALSE(loader.archive_progress());

    const auto broken = fixture.root / "broken.zip";
    write_archive(broken, {{"broken.nes", {1, 2, 3}}});
    request.path = broken.string();
    request.member.clear();
    request.archive_observer = {};
    REQUIRE(start_after_cleanup(loader, request));
    CHECK_FALSE(wait_for_rom(loader));
    CHECK_FALSE(loader.archive_progress());

    const auto raw = fixture.root / "raw.nes";
    REQUIRE(core::write_binary_file_atomic(raw.string(), make_rom(), "ROM"));
    request.path = raw.string();
    REQUIRE(start_after_cleanup(loader, request));
    REQUIRE(wait_for_rom(loader));
    CHECK_FALSE(loader.archive_progress());
}

TEST_CASE("Retrying an owned archive selection after repair preserves the active session",
          "[rom-source][archive][async][recovery]") {
    ArchiveFixture fixture;
    const auto current = fixture.root / "current.nes";
    REQUIRE(core::write_binary_file_atomic(current.string(), make_rom(63), "ROM"));
    for (bool seven_zip : {false, true}) {
        for (int failure : {0, 1, 2}) {
            for (bool paused : {false, true}) {
                INFO(seven_zip);
                INFO(failure);
                INFO(paused);
                const bool fds = failure == 1;
                const auto path = fixture.root / (seven_zip ? "retry.7z" : "retry.zip");
                const auto bios = fixture.root / "retry-bios.bin";
                std::filesystem::remove(path);
                std::filesystem::remove(bios);
                const std::string member = fds ? "selected.fds" : "selected.nes";
                const auto bytes = fds ? mapperbus::tests::make_fds_image(2) : make_rom(77);
                if (failure == 0) {
                    REQUIRE(core::write_binary_file_atomic(
                        path.string(), std::vector<Byte>{1, 2, 3}, "archive"));
                } else if (fds) {
                    write_archive(path, {{member, bytes}}, seven_zip);
                } else {
                    // Metadata/read failure, recoverable without choosing a new path.
                    std::filesystem::create_directory(path);
                }
                EmulationSession session(std::make_unique<platform::NullVideo>(),
                                         std::make_unique<platform::NullAudio>(),
                                         std::make_unique<platform::NullInput>());
                StateStorageSettings storage;
                storage.directory = fixture.root / "states";
                session.set_state_storage(storage);
                REQUIRE(session.open_rom(current.string()));
                session.emulator().step_frame();
                session.set_paused(paused);
                const auto snapshot = session.emulator().save_state();
                const auto identity = session.game_identity();
                RomLoadRequest request;
                request.path = path.string();
                request.member = member;
                request.fds_bios_path = bios.string();
                request.persistence_directory = fixture.root / "data";
                request.state_storage = storage;
                AsyncRomLoader loader;
                REQUIRE(loader.start(request));
                auto failed = wait_for_rom(loader);
                REQUIRE_FALSE(failed);
                CHECK(session.paused() == paused);
                CHECK(session.game_identity() == identity);
                CHECK(session.emulator().save_state() == snapshot);
                std::filesystem::remove(path);
                // A second candidate ensures Retry must retain the exact selection.
                write_archive(path, {{"other.nes", make_rom(22)}, {member, bytes}}, seven_zip);
                REQUIRE(core::write_binary_file_atomic(
                    bios.string(), mapperbus::tests::make_fds_bios(), "BIOS"));
                REQUIRE(start_after_cleanup(loader, request));
                auto prepared = wait_for_rom(loader);
                REQUIRE(prepared);
                REQUIRE(prepared->emulator);
                CHECK(prepared->member == member);
                CHECK(prepared->path == path.string());
                CHECK(session.paused() == paused);
                CHECK(session.emulator().save_state() == snapshot);
                session.adopt_rom(std::move(*prepared));
                CHECK(session.current_rom_member() == member);
                CHECK(session.emulator().is_fds() == fds);
                if (fds) {
                    CHECK(session.emulator().fds().side_count() == 2);
                } else {
                    session.emulator().step_frame();
                    CHECK(session.emulator().read_cpu(0x6000) == 77);
                }
            }
        }
    }
}

TEST_CASE("FDS BIOS validation reads only an exact capped regular 8 KiB file",
          "[rom-source][fds][bios]") {
    ArchiveFixture fixture;
    const auto path = fixture.root / "selected.bin";
    const auto good = mapperbus::tests::make_fds_bios();
    for (std::size_t size : {0UZ, 8191UZ, 8192UZ, 8193UZ}) {
        INFO(size);
        auto bytes = good;
        bytes.resize(size);
        REQUIRE(core::write_binary_file_atomic(path.string(), bytes, "BIOS"));
        auto result = read_fds_bios(path.string());
        CHECK(result.has_value() == (size == 8192));
        if (result)
            CHECK(*result == good);
    }
    CHECK_FALSE(read_fds_bios(fixture.root.string()));
    CHECK_FALSE(read_fds_bios((fixture.root / "missing.bin").string()));
}

TEST_CASE("FDS BIOS diagnostics retain raw and automatically resolved ZIP and 7z selections",
          "[rom-source][fds][bios][async]") {
    ArchiveFixture fixture;
    const auto bios = fixture.root / "bios.bin";
    const auto raw = fixture.root / "game.fds";
    const auto disk = mapperbus::tests::make_fds_image(2);
    REQUIRE(core::write_binary_file_atomic(raw.string(), disk, "disk"));
    for (int format : {0, 1, 2}) {
        const auto path = format == 0 ? raw : fixture.root / (format == 1 ? "disk.zip" : "disk.7z");
        if (format != 0)
            write_archive(path, {{"folder/Selected.fds", disk}}, format == 2);
        RomLoadRequest request;
        request.path = path.string();
        request.fds_bios_path = bios.string();
        request.persistence_directory = fixture.root / "data";
        request.state_storage.directory = fixture.root / "states";
        AsyncRomLoader loader;
        for (bool short_bios : {false, true}) {
            std::filesystem::remove(bios);
            if (short_bios)
                REQUIRE(
                    core::write_binary_file_atomic(bios.string(), std::vector<Byte>(8191), "BIOS"));
            REQUIRE(loader.start(request));
            REQUIRE_FALSE(wait_for_rom(loader));
            REQUIRE(loader.fds_bios_error_member());
            CHECK(*loader.fds_bios_error_member() == (format == 0 ? "" : "folder/Selected.fds"));
        }
        REQUIRE(core::write_binary_file_atomic(
            bios.string(), mapperbus::tests::make_fds_bios(), "BIOS"));
        REQUIRE(start_after_cleanup(loader, request));
        auto prepared = wait_for_rom(loader);
        REQUIRE(prepared);
        REQUIRE(prepared->emulator);
        CHECK(prepared->emulator->is_fds());
        CHECK_FALSE(loader.fds_bios_error_member());
        if (format == 0)
            REQUIRE(core::write_binary_file_atomic(
                path.string(), std::vector<Byte>{1, 2, 3}, "bad disk"));
        else
            write_archive(path, {{"folder/Selected.fds", {1, 2, 3}}}, format == 2);
        REQUIRE(start_after_cleanup(loader, request));
        REQUIRE_FALSE(wait_for_rom(loader));
        CHECK_FALSE(loader.fds_bios_error_member()); // Disk errors are not BIOS errors.
    }
}

TEST_CASE("BIOS diagnostics ignore error text and late notifications from cancelled readers",
          "[rom-source][bios][async][cancel]") {
    ArchiveFixture fixture;
    AsyncRomLoader text_only(
        AsyncRomLoader::Prepare{[](const RomLoadRequest&) -> core::Result<PreparedRom> {
            return std::unexpected("FDS BIOS in a generic archive error is not a BIOS diagnostic");
        }});
    REQUIRE(text_only.start({}));
    REQUIRE_FALSE(wait_for_rom(text_only));
    CHECK_FALSE(text_only.fds_bios_error_member());
    const auto raw = fixture.root / "ready.nes";
    REQUIRE(core::write_binary_file_atomic(raw.string(), make_rom(), "ROM"));
    auto gate = std::make_shared<ArchiveCheckpointGate>();
    const ReleaseArchiveCheckpoint cleanup{gate};
    AsyncRomLoader loader(AsyncRomLoader::CancellablePrepare{
        [gate](const RomLoadRequest& request, std::stop_token stop) -> core::Result<PreparedRom> {
            if (request.path != "blocked")
                return prepare_rom(request, stop);
            gate->observe({ArchiveReadPhase::Data, 1, 1});
            request.on_fds_bios_error("obsolete.fds");
            gate->finish({});
            return std::unexpected("obsolete");
        }});
    RomLoadRequest request;
    request.path = "blocked";
    REQUIRE(loader.start(request));
    REQUIRE(gate->wait(&ArchiveCheckpointGate::entered));
    REQUIRE(loader.cancel());
    CHECK_FALSE(loader.fds_bios_error_member());
    request.path = raw.string();
    request.state_storage.directory = fixture.root / "states";
    REQUIRE(loader.start(request));
    REQUIRE(wait_for_rom(loader));
    gate->release();
    REQUIRE(gate->wait(&ArchiveCheckpointGate::finished));
    CHECK_FALSE(loader.fds_bios_error_member());
    CHECK_FALSE(loader.poll());
}

namespace {
core::Result<std::string> wait_for_bios(AsyncFdsBiosValidation& checking) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        if (auto result = checking.poll())
            return std::move(*result);
        std::this_thread::yield();
    }
    return std::unexpected("Timed out waiting for BIOS validation");
}
} // namespace

TEST_CASE("Background BIOS validation owns paths and drops cancelled checks without joining",
          "[rom-source][fds][bios][async]") {
    ArchiveFixture fixture;
    const auto blocked = fixture.root / "blocked.bin";
    const auto ready = fixture.root / "ready.bin";
    const auto bytes = mapperbus::tests::make_fds_bios();
    REQUIRE(core::write_binary_file_atomic(blocked.string(), bytes, "BIOS"));
    REQUIRE(core::write_binary_file_atomic(ready.string(), bytes, "BIOS"));
    const auto ui_thread = std::this_thread::get_id();
    auto worker_only = std::make_shared<std::atomic_bool>(true);
    auto gate = std::make_shared<ArchiveCheckpointGate>();
    const ReleaseArchiveCheckpoint cleanup{gate};
    AsyncFdsBiosValidation checking([gate, blocked, ui_thread, worker_only](const auto& path) {
        if (std::this_thread::get_id() == ui_thread)
            worker_only->store(false);
        if (path == blocked.string())
            gate->observe({ArchiveReadPhase::Data, 1, 1});
        auto result = read_fds_bios(path);
        if (path == blocked.string())
            gate->finish(result ? "" : result.error());
        return result;
    });
    std::string selected = blocked.string();
    REQUIRE(checking.start(selected));
    selected = ready.string();
    REQUIRE(gate->wait(&ArchiveCheckpointGate::entered));
    CHECK_FALSE(checking.start(selected));
    REQUIRE(checking.cancel());
    REQUIRE(checking.start(selected));
    selected = "missing.bin";
    auto result = wait_for_bios(checking);
    REQUIRE(result);
    CHECK(*result == ready.string());
    gate->release();
    REQUIRE(gate->wait(&ArchiveCheckpointGate::finished));
    CHECK(gate->error.empty());
    CHECK(worker_only->load());
    CHECK_FALSE(checking.poll());
    CHECK_FALSE(checking.cancel());
    auto retained = read_fds_bios(ready.string());
    REQUIRE(retained);
    CHECK(*retained == bytes);
}

TEST_CASE("Background BIOS validation rechecks injected bytes and retires a blocked reader safely",
          "[rom-source][fds][bios][async]") {
    auto gate = std::make_shared<ArchiveCheckpointGate>();
    const ReleaseArchiveCheckpoint cleanup{gate};
    {
        AsyncFdsBiosValidation checking(
            [gate](const std::string& path) -> core::Result<std::vector<Byte>> {
                if (path == "short")
                    return std::vector<Byte>(8191);
                gate->observe({ArchiveReadPhase::Data, 1, 1});
                gate->finish({});
                return std::vector<Byte>(8192);
            });
        REQUIRE(checking.start("short"));
        auto result = wait_for_bios(checking);
        REQUIRE_FALSE(result);
        CHECK(result.error().find("8192") != std::string::npos);
        REQUIRE(checking.start("blocked"));
        REQUIRE(gate->wait(&ArchiveCheckpointGate::entered));
    }
    gate->release();
    REQUIRE(gate->wait(&ArchiveCheckpointGate::finished));
}

} // namespace mapperbus::app

namespace mapperbus::app {
namespace {

TEST_CASE(
    "Datach reader storage is shared by raw ZIP and 7z games independently of cartridge EEPROM",
    "[app][archive][datach]") {
    ArchiveFixture fixture;
    const auto storage = fixture.root / "storage";
    const auto unit = storage / "devices" / "datach.sav";
    REQUIRE(ensure_state_directory(unit.parent_path()));
    REQUIRE(core::write_binary_file_atomic(unit.string(), std::vector<Byte>(256U, 0xA5U), "unit"));
    for (const bool external : {false, true}) {
        std::vector<Byte> bytes(16U + 32768U, 0U);
        bytes[0] = 'N';
        bytes[1] = 'E';
        bytes[2] = 'S';
        bytes[3] = 0x1AU;
        bytes[4] = 2U;
        bytes[6] = external ? 0xD2U : 0xD0U;
        bytes[7] = 0x98U;
        bytes[10] = external ? 0x10U : 0U;
        bytes[11] = 7U;
        bytes[16U] = 0x4CU;
        bytes[17U] = 0U;
        bytes[18U] = 0x80U;
        bytes[bytes.size() - 3U] = 0x80U;
        const auto battery =
            storage / "battery" / (core::sha256_hex(core::rom_sha256(bytes)) + ".sav");
        if (external) {
            REQUIRE(ensure_state_directory(battery.parent_path()));
            REQUIRE(core::write_binary_file_atomic(
                battery.string(), std::vector<Byte>(128U, 0x5AU), "game"));
        }
        for (const bool seven_zip : {false, true}) {
            const auto path = fixture.root / (seven_zip ? "datach.7z" : "datach.zip");
            write_archive(path, {{.name = "game.nes", .bytes = bytes}}, seven_zip);
            core::Emulator emulator;
            REQUIRE(load_rom_source(emulator, path.string(), "game.nes", {}, storage));
            REQUIRE(emulator.scan_barcode("96385074", 10U));
            REQUIRE(emulator.flush_persistent_data());
            const auto unit_data = core::read_binary_file_capped(unit.string(), 256U, "unit");
            REQUIRE(unit_data);
            REQUIRE(*unit_data == std::vector<Byte>(256U, 0xA5U));
            if (external) {
                const auto game = core::read_binary_file_capped(battery.string(), 128U, "game");
                REQUIRE(game);
                REQUIRE(*game == std::vector<Byte>(128U, 0x5AU));
            } else
                REQUIRE_FALSE(std::filesystem::exists(battery));
        }
        const auto raw = fixture.root / "datach.nes";
        REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "ROM"));
        core::Emulator emulator;
        REQUIRE(load_rom_source(emulator, raw.string(), {}, {}, storage));
        REQUIRE(emulator.flush_persistent_data());
        const auto unit_data = core::read_binary_file_capped(unit.string(), 256U, "unit");
        REQUIRE(unit_data);
        REQUIRE(*unit_data == std::vector<Byte>(256U, 0xA5U));
    }
}

} // namespace
} // namespace mapperbus::app

namespace mapperbus::app {
namespace {
TEST_CASE(
    "Raw ZIP and 7z self-flash games persist chip bytes separately from immutable ROM identity",
    "[app][archive][flash]") {
    ArchiveFixture fixture;
    const auto storage = fixture.root / "storage";
    for (const uint16_t id : {30U, 111U}) {
        const auto bytes = mapperbus::tests::flash_rom(id);
        const auto identity = core::rom_sha256(bytes);
        const auto save = storage / "battery" / (core::sha256_hex(identity) + ".sav");
        for (const bool seven_zip : {false, true}) {
            const auto path = fixture.root / (seven_zip ? "flash.7z" : "flash.zip");
            write_archive(path, {{.name = "game.nes", .bytes = bytes}}, seven_zip);
            core::Emulator emulator;
            REQUIRE(load_rom_source(emulator, path.string(), "game.nes", {}, storage));
            REQUIRE(emulator.has_battery());
            emulator.reset();
            emulator.step_frame();
            REQUIRE(emulator.read_cpu(0x10U) == 0x5AU);
            REQUIRE(emulator.content_hash() == identity);
            REQUIRE(emulator.flush_persistent_data());
            const auto data = core::read_binary_file_capped(save.string(), 524288U, "flash");
            REQUIRE(data);
            REQUIRE(data->size() == 524288U);
            REQUIRE((*data)[0x8100U] == 0x5AU);
            core::Emulator restored;
            REQUIRE(load_rom_source(restored, path.string(), "game.nes", {}, storage));
            const auto copy = (fixture.root / "copy.sav").string();
            REQUIRE(restored.save_battery_ram(copy));
            const auto reloaded = core::read_binary_file_capped(copy, 524288U, "flash");
            REQUIRE(reloaded);
            REQUIRE((*reloaded == *data));
        }
        const auto raw = fixture.root / (std::to_string(id) + ".nes");
        REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "ROM"));
        core::Emulator emulator;
        REQUIRE(load_rom_source(emulator, raw.string(), {}, {}, storage));
        emulator.reset();
        emulator.step_frame();
        REQUIRE(emulator.flush_persistent_data());
        const auto source = core::read_binary_file_capped(raw.string(), bytes.size(), "ROM");
        REQUIRE(source);
        REQUIRE((*source == bytes));
    }
}
} // namespace
} // namespace mapperbus::app

namespace mapperbus::app {
namespace {
TEST_CASE("Board profiles select Nitra wiring before raw or archived cartridge installation",
          "[rom-source][nitra250]") {
    ArchiveFixture fixture;
    std::vector<Byte> image(16U + 0x20000U + 0x20000U);
    image[0] = 'N';
    image[1] = 'E';
    image[2] = 'S';
    image[3] = 0x1AU;
    image[4] = 8U;
    image[5] = 16U;
    image[6] = 0xA1U;
    image[7] = 0xF8U;
    for (std::size_t i = 0U; i < 0x20000U; ++i)
        image[16U + i] = static_cast<Byte>(i / 8192U);
    // Native bank select $8046, bank data $8403; upper-window A13 differs.
    constexpr std::array<Byte, 16> kCode = {0xA9U,
                                            0xFFU,
                                            0x8DU,
                                            0x46U,
                                            0x80U,
                                            0x8DU,
                                            3U,
                                            0x84U,
                                            0xADU,
                                            0U,
                                            0xC0U,
                                            0x85U,
                                            0x10U,
                                            0x4CU,
                                            0x0DU,
                                            0xE0U};
    std::ranges::copy(kCode, image.begin() + 16U + 0x1E000U);
    for (std::size_t v = 16U + 0x1FFFAU; v < 16U + 0x20000U; v += 2U) {
        image[v] = 0U;
        image[v + 1U] = 0xE0U;
    }
    const auto raw = fixture.root / "nitra.nes";
    REQUIRE(core::write_binary_file_atomic(raw.string(), image, "Nitra ROM"));
    const auto nrom = fixture.root / "nrom.nes";
    REQUIRE(core::write_binary_file_atomic(nrom.string(), make_rom(), "NROM"));
    for (int format = 0; format < 3; ++format) {
        const auto path =
            format == 0 ? raw : fixture.root / (format == 1 ? "nitra.zip" : "nitra.7z");
        const std::string member = format == 0 ? "" : "folder/nitra.nes";
        if (format != 0)
            write_archive(path, {{member, image}}, format == 2);
        core::Emulator emulator;
        REQUIRE(load_rom_source(
            emulator, path.string(), member, {}, fixture.root, {}, {}, {}, "nitra-queen-bee-v"));
        emulator.reset();
        emulator.step_frame();
        REQUIRE(emulator.read_cpu(0x10U) == 2U);
        const auto queen = emulator.save_state();
        auto invalid = load_rom_source(
            emulator, path.string(), member, {}, fixture.root, {}, {}, {}, "unknown");
        REQUIRE_FALSE(invalid);
        REQUIRE((emulator.save_state() == queen));
        REQUIRE_FALSE(load_rom_source(
            emulator, nrom.string(), {}, {}, fixture.root, {}, {}, {}, "nitra-queen-bee-v"));
        REQUIRE((emulator.save_state() == queen));
        REQUIRE(load_rom_source(
            emulator, path.string(), member, {}, fixture.root, {}, {}, {}, "nitra-l401"));
        emulator.reset();
        emulator.step_frame();
        REQUIRE(emulator.read_cpu(0x10U) == 3U);
        const auto standard = emulator.save_state();
        REQUIRE_FALSE(emulator.load_state(queen));
        REQUIRE((emulator.save_state() == standard));
        const auto disk = fixture.root / (format == 0   ? "disk.fds"
                                          : format == 1 ? "disk.zip"
                                                        : "disk.7z");
        if (format == 0)
            REQUIRE(core::write_binary_file_atomic(disk.string(), std::vector<Byte>(16U), "disk"));
        else
            write_archive(disk, {{"disk.fds", std::vector<Byte>(16U)}}, format == 2);
        const auto rejected = load_rom_source(emulator,
                                              disk.string(),
                                              format == 0 ? "" : "disk.fds",
                                              {},
                                              fixture.root,
                                              {},
                                              {},
                                              {},
                                              "nitra-queen-bee-v");
        REQUIRE_FALSE(rejected);
        REQUIRE(rejected.error().find("Board profiles require a cartridge") != std::string::npos);
        REQUIRE((emulator.save_state() == standard));
    }
    REQUIRE(core::read_binary_file_capped(raw.string(), image.size(), "ROM") ==
            core::Result<std::vector<Byte>>(image));
}

TEST_CASE("Reset-driven mapper startup and power cycling remain distinct across loading paths",
          "[rom-source][mapper230][reset]") {
    ArchiveFixture fixture;
    for (bool legacy : {false, true}) {
        const auto raw = fixture.root / (legacy ? "legacy230.nes" : "native230.nes");
        const auto archive = fixture.root / (legacy ? "legacy230.zip" : "native230.zip");
        const auto bytes = tests::make_mapper230_rom(legacy);
        REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "mapper 230 fixture"));
        write_archive(archive, {{"22in1.nes", bytes}});
        EmulationSession session(std::make_unique<platform::NullVideo>(),
                                 std::make_unique<platform::NullAudio>(),
                                 std::make_unique<platform::NullInput>());
        REQUIRE(session.open_rom(raw.string()));
        auto& e = session.emulator();
        REQUIRE(e.read_cpu(0x9A00U) == 0U);
        REQUIRE(e.read_cpu(0xFA00U) == 7U);
        e.step_frame();
        REQUIRE(e.read_cpu(0x12U) == 0xC7U);
        session.reset();
        e.step_frame();
        REQUIRE(e.read_cpu(0x12U) == 0xD7U);
        session.power_cycle();
        e.step_frame();
        REQUIRE(e.read_cpu(0x12U) == 0xC7U);
        REQUIRE(e.read_cpu(0x14U) == 0U);
        session.reset();
        e.step_frame();
        REQUIRE(e.read_cpu(0x12U) == 0xD7U);
        REQUIRE(session.open_rom(raw.string()));
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);

        RomLoadRequest request;
        request.path = archive.string();
        request.member = "22in1.nes";
        request.state_storage.directory = fixture.root / "states";
        auto prepared = prepare_rom(request);
        REQUIRE(prepared);
        REQUIRE(prepared->emulator);
        REQUIRE(prepared->emulator->read_cpu(0x9A00U) == 0U);
        REQUIRE(prepared->emulator->read_cpu(0xFA00U) == 7U);
        prepared->emulator->step_frame();
        REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
        prepared->emulator->reset();
        prepared->emulator->step_frame();
        REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xD7U);
        session.adopt_rom(std::move(*prepared));
        REQUIRE(session.emulator().read_cpu(0x12U) == 0xD7U);
        session.reset();
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
        session.reset();
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x12U) == 0xD7U);
        session.power_cycle();
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
        REQUIRE_FALSE(
            std::filesystem::exists(std::filesystem::path(raw).replace_extension(".sav")));
    }
}

TEST_CASE("Mapper 233 reset-selected outer bank survives preparation adoption and state replay",
          "[rom-source][mapper233][reset]") {
    ArchiveFixture fixture;
    for (bool legacy : {false, true}) {
        const auto raw = fixture.root / (legacy ? "legacy233.nes" : "native233.nes");
        const auto archive = fixture.root / (legacy ? "legacy233.zip" : "native233.zip");
        const auto bytes = tests::make_mapper233_rom(0U, legacy);
        REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "mapper 233 fixture"));
        write_archive(archive, {{"42games.nes", bytes}});
        EmulationSession session(std::make_unique<platform::NullVideo>(),
                                 std::make_unique<platform::NullAudio>(),
                                 std::make_unique<platform::NullInput>());
        REQUIRE(session.open_rom(raw.string()));
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
        REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
        session.reset();
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x14U) == 32U);
        REQUIRE(session.emulator().read_cpu(0x15U) == 0x5AU);
        const auto warm = session.emulator().save_state();
        session.power_cycle();
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
        REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
        REQUIRE(session.emulator().load_state(warm));
        session.reset();
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
        session.reset();
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x14U) == 32U);
        REQUIRE(session.open_rom(raw.string()));
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
        RomLoadRequest request;
        request.path = archive.string();
        request.member = "42games.nes";
        request.state_storage.directory = fixture.root / "states";
        auto prepared = prepare_rom(request);
        REQUIRE(prepared);
        REQUIRE(prepared->emulator);
        prepared->emulator->step_frame();
        REQUIRE(prepared->emulator->read_cpu(0x14U) == 0U);
        prepared->emulator->reset();
        prepared->emulator->step_frame();
        REQUIRE(prepared->emulator->read_cpu(0x14U) == 32U);
        session.adopt_rom(std::move(*prepared));
        REQUIRE(session.emulator().read_cpu(0x14U) == 32U);
        session.reset();
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
        session.power_cycle();
        session.emulator().step_frame();
        REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
        REQUIRE_FALSE(
            std::filesystem::exists(std::filesystem::path(raw).replace_extension(".sav")));
    }
}

TEST_CASE("Maxi 15 loading paths retain one-way locks and RAM execution until reset",
          "[rom-source][mapper234][reset]") {
    ArchiveFixture fixture;
    const auto registers = [](const core::Emulator& e) {
        const auto bytes = e.save_state();
        core::StateWriter tail;
        core::Controller{}.save_state(tail);
        core::Controller{}.save_state(tail);
        const auto offset = bytes.size() - tail.data().size() - 5U;
        return std::array<Byte, 3>{bytes[offset + 2U], bytes[offset + 3U], bytes[offset + 4U]};
    };
    for (unsigned population = 0U; population < 3U; ++population)
        for (bool legacy : {false, true}) {
            const bool floating = population == 1U && !legacy;
            const auto outer =
                static_cast<Byte>(floating ? 0x30U : (population == 0U ? 0xC7U : 0xE7U));
            const auto marker = static_cast<Byte>(floating ? 0xD7U : 0xC7U);
            const auto stem = std::to_string(population) + (legacy ? "-legacy" : "-native");
            const auto raw = fixture.root / (stem + ".nes");
            const auto archive = fixture.root / (stem + ".zip");
            const auto bytes =
                tests::make_mapper234_rom(population, outer, false, floating, legacy);
            REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "Maxi 15 fixture"));
            write_archive(archive, {{"maxi15.nes", bytes}});
            EmulationSession session(std::make_unique<platform::NullVideo>(),
                                     std::make_unique<platform::NullAudio>(),
                                     std::make_unique<platform::NullInput>());
            REQUIRE(session.open_rom(raw.string()));
            REQUIRE((registers(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == marker);
            REQUIRE((registers(session.emulator()) == std::array<Byte, 3>{outer, 0x71U, 2U}));
            const auto locked = session.emulator().save_state();
            session.reset();
            REQUIRE((registers(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == marker);
            session.power_cycle();
            REQUIRE((registers(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
            REQUIRE(session.emulator().load_state(locked));
            REQUIRE((registers(session.emulator()) == std::array<Byte, 3>{outer, 0x71U, 2U}));
            REQUIRE(session.open_rom(raw.string()));
            REQUIRE((registers(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
            RomLoadRequest request;
            request.path = archive.string();
            request.member = "maxi15.nes";
            request.state_storage.directory = fixture.root / "states";
            auto prepared = prepare_rom(request);
            REQUIRE(prepared);
            REQUIRE(prepared->emulator);
            REQUIRE((registers(*prepared->emulator) == std::array<Byte, 3>{0U, 0U, 0U}));
            prepared->emulator->step_frame();
            REQUIRE(prepared->emulator->read_cpu(0x12U) == marker);
            session.adopt_rom(std::move(*prepared));
            REQUIRE((registers(session.emulator()) == std::array<Byte, 3>{outer, 0x71U, 2U}));
            session.power_cycle();
            REQUIRE((registers(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
            REQUIRE_FALSE(
                std::filesystem::exists(std::filesystem::path(raw).replace_extension(".sav")));
        }
}

TEST_CASE("Golden Game loading paths preserve CHR RAM and empty sockets until console reset",
          "[rom-source][mapper235][reset]") {
    ArchiveFixture fixture;
    const auto memory = [](const core::Emulator& e) {
        const auto bytes = e.save_state();
        core::StateWriter tail;
        core::Controller{}.save_state(tail);
        core::Controller{}.save_state(tail);
        const auto offset = bytes.size() - tail.data().size() - 8196U;
        return std::array<Byte, 3>{
            bytes[offset + 2U], bytes[offset + 3U], bytes[offset + 4U + 0x123U]};
    };
    for (Byte sockets : {1U, 5U, 7U, 15U})
        for (bool legacy : {false, true}) {
            if (legacy && sockets == 15U)
                continue;
            const bool floating = sockets == 5U && !legacy;
            const auto marker = floating ? 0xD7U : 0xC7U;
            const std::array<Byte, 3> running = floating ? std::array<Byte, 3>{0U, 1U, 0xA7U}
                                                         : std::array<Byte, 3>{0x1FU, 0x3CU, 0x5AU};
            const auto stem = std::to_string(sockets) + (legacy ? "-legacy" : "-native");
            const auto raw = fixture.root / (stem + ".nes");
            const auto archive = fixture.root / (stem + ".zip");
            const auto bytes = tests::make_mapper235_rom(sockets, legacy, true, floating);
            REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "Golden Game fixture"));
            write_archive(archive, {{"golden.nes", bytes}});
            EmulationSession session(std::make_unique<platform::NullVideo>(),
                                     std::make_unique<platform::NullAudio>(),
                                     std::make_unique<platform::NullInput>());
            REQUIRE(session.open_rom(raw.string()));
            REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == marker);
            REQUIRE(memory(session.emulator()) == running);
            const auto saved = session.emulator().save_state();
            session.reset();
            REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, running[2]}));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == marker);
            REQUIRE(session.emulator().read_cpu(0x14U) == running[2]);
            session.power_cycle();
            REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
            REQUIRE(session.emulator().load_state(saved));
            REQUIRE(memory(session.emulator()) == running);
            REQUIRE(session.open_rom(raw.string()));
            REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
            RomLoadRequest request;
            request.path = archive.string();
            request.member = "golden.nes";
            request.state_storage.directory = fixture.root / "states";
            auto prepared = prepare_rom(request);
            REQUIRE(prepared);
            REQUIRE(prepared->emulator);
            REQUIRE((memory(*prepared->emulator) == std::array<Byte, 3>{0U, 0U, 0U}));
            prepared->emulator->step_frame();
            REQUIRE(prepared->emulator->read_cpu(0x12U) == marker);
            session.adopt_rom(std::move(*prepared));
            REQUIRE(memory(session.emulator()) == running);
            session.reset();
            REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, running[2]}));
            session.power_cycle();
            REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
            REQUIRE_FALSE(
                std::filesystem::exists(std::filesystem::path(raw).replace_extension(".sav")));
        }
}

TEST_CASE("Realtec loading paths preserve both latches and volatile CHR through adoption and reset",
          "[rom-source][mapper236][reset]") {
    ArchiveFixture fixture;
    const auto memory = [](const core::Emulator& e, unsigned population) {
        const auto bytes = e.save_state();
        core::StateWriter tail;
        core::Controller{}.save_state(tail);
        core::Controller{}.save_state(tail);
        const auto offset = bytes.size() - tail.data().size() - (population == 2U ? 8196U : 4U);
        return std::array<Byte, 3>{bytes[offset + 2U],
                                   bytes[offset + 3U],
                                   population == 2U ? bytes[offset + 4U + 0x123U] : Byte{0U}};
    };
    for (unsigned population = 0U; population < 3U; ++population)
        for (bool legacy : {false, true}) {
            const std::array<Byte, 3> running = population == 2U
                                                    ? std::array<Byte, 3>{0x27U, 0x37U, 0x5AU}
                                                    : std::array<Byte, 3>{0x2FU, 0x3FU, 0U};
            const auto stem = std::to_string(population) + (legacy ? "-legacy" : "-native");
            const auto raw = fixture.root / (stem + ".nes");
            const auto archive = fixture.root / (stem + ".zip");
            const auto bytes = tests::make_mapper236_rom(population, 0U, legacy);
            REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "Realtec fixture"));
            write_archive(archive, {{"realtec.nes", bytes}});
            EmulationSession session(std::make_unique<platform::NullVideo>(),
                                     std::make_unique<platform::NullAudio>(),
                                     std::make_unique<platform::NullInput>());
            REQUIRE(session.open_rom(raw.string()));
            REQUIRE((memory(session.emulator(), population) == std::array<Byte, 3>{0U, 0U, 0U}));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(memory(session.emulator(), population) == running);
            const auto saved = session.emulator().save_state();
            session.reset();
            REQUIRE((memory(session.emulator(), population) ==
                     std::array<Byte, 3>{0U, 0U, running[2]}));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x14U) == running[2]);
            session.power_cycle();
            REQUIRE((memory(session.emulator(), population) == std::array<Byte, 3>{0U, 0U, 0U}));
            REQUIRE(session.emulator().load_state(saved));
            REQUIRE(memory(session.emulator(), population) == running);
            REQUIRE(session.open_rom(raw.string()));
            REQUIRE((memory(session.emulator(), population) == std::array<Byte, 3>{0U, 0U, 0U}));
            RomLoadRequest request;
            request.path = archive.string();
            request.member = "realtec.nes";
            request.state_storage.directory = fixture.root / "states";
            auto prepared = prepare_rom(request);
            REQUIRE(prepared);
            REQUIRE(prepared->emulator);
            REQUIRE((memory(*prepared->emulator, population) == std::array<Byte, 3>{0U, 0U, 0U}));
            prepared->emulator->step_frame();
            REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
            session.adopt_rom(std::move(*prepared));
            REQUIRE(memory(session.emulator(), population) == running);
            session.reset();
            REQUIRE((memory(session.emulator(), population) ==
                     std::array<Byte, 3>{0U, 0U, running[2]}));
            session.power_cycle();
            REQUIRE((memory(session.emulator(), population) == std::array<Byte, 3>{0U, 0U, 0U}));
            REQUIRE_FALSE(
                std::filesystem::exists(std::filesystem::path(raw).replace_extension(".sav")));
        }
}

TEST_CASE("Teletubbies loading paths retain locked type mode and CHR RAM until console reset",
          "[rom-source][mapper237][reset]") {
    ArchiveFixture fixture;
    const auto memory = [](const core::Emulator& e) {
        const auto bytes = e.save_state();
        core::StateWriter tail;
        core::Controller{}.save_state(tail);
        core::Controller{}.save_state(tail);
        const auto offset = bytes.size() - tail.data().size() - 8196U;
        return std::array<Byte, 3>{
            bytes[offset + 2U], bytes[offset + 3U], bytes[offset + 4U + 0x123U]};
    };
    for (unsigned mode = 0U; mode < 4U; ++mode)
        for (bool type : {false, true})
            for (bool legacy : {false, true}) {
                const std::array<Byte, 3> running{
                    static_cast<Byte>(type ? 7U : 6U), static_cast<Byte>(mode * 64U + 62U), 0x5AU};
                const auto stem = std::to_string(mode) + (type ? "-type" : "-normal") +
                                  (legacy ? "-legacy" : "-native");
                const auto raw = fixture.root / (stem + ".nes");
                const auto archive = fixture.root / (stem + ".zip");
                const auto bytes = tests::make_mapper237_rom(mode, type, 7U, legacy);
                REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "Teletubbies fixture"));
                write_archive(archive, {{"teletubbies.nes", bytes}});
                EmulationSession session(std::make_unique<platform::NullVideo>(),
                                         std::make_unique<platform::NullAudio>(),
                                         std::make_unique<platform::NullInput>());
                REQUIRE(session.open_rom(raw.string()));
                REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
                session.emulator().step_frame();
                REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                REQUIRE(memory(session.emulator()) == running);
                const auto saved = session.emulator().save_state();
                session.reset();
                REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0x5AU}));
                session.emulator().step_frame();
                REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                REQUIRE(session.emulator().read_cpu(0x14U) == 0x5AU);
                session.power_cycle();
                REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
                REQUIRE(session.emulator().load_state(saved));
                REQUIRE(memory(session.emulator()) == running);
                REQUIRE(session.open_rom(raw.string()));
                REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
                RomLoadRequest request;
                request.path = archive.string();
                request.member = "teletubbies.nes";
                request.state_storage.directory = fixture.root / "states";
                auto prepared = prepare_rom(request);
                REQUIRE(prepared);
                REQUIRE(prepared->emulator);
                REQUIRE((memory(*prepared->emulator) == std::array<Byte, 3>{0U, 0U, 0U}));
                prepared->emulator->step_frame();
                REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
                session.adopt_rom(std::move(*prepared));
                REQUIRE(memory(session.emulator()) == running);
                session.reset();
                REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0x5AU}));
                session.power_cycle();
                REQUIRE((memory(session.emulator()) == std::array<Byte, 3>{0U, 0U, 0U}));
                REQUIRE_FALSE(
                    std::filesystem::exists(std::filesystem::path(raw).replace_extension(".sav")));
            }
}

TEST_CASE("Contra Fighter loading paths preserve protection on reset and clear it on cold start",
          "[rom-source][mapper238][reset]") {
    ArchiveFixture fixture;
    const auto latch = [](const core::Emulator& e) {
        const auto bytes = e.save_state();
        core::StateWriter tail;
        core::Controller{}.save_state(tail);
        core::Controller{}.save_state(tail);
        return bytes[bytes.size() - tail.data().size() - 1U];
    };
    for (bool legacy : {false, true})
        for (bool vertical : {false, true}) {
            const auto stem = std::string(legacy ? "legacy" : "native") + (vertical ? "-v" : "-h");
            const auto raw = fixture.root / (stem + ".nes"),
                       archive = fixture.root / (stem + ".zip");
            const auto bytes = tests::make_mapper238_rom(legacy, vertical);
            REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "Contra Fighter fixture"));
            write_archive(archive, {{"contra.nes", bytes}});
            EmulationSession session(std::make_unique<platform::NullVideo>(),
                                     std::make_unique<platform::NullAudio>(),
                                     std::make_unique<platform::NullInput>());
            REQUIRE(session.open_rom(raw.string()));
            REQUIRE(latch(session.emulator()) == 0U);
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x11U) >= 3U);
            REQUIRE(latch(session.emulator()) == 3U);
            const auto saved = session.emulator().save_state();
            session.reset();
            REQUIRE(latch(session.emulator()) == 3U);
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x14U) == 3U);
            session.power_cycle();
            REQUIRE(latch(session.emulator()) == 0U);
            REQUIRE(session.emulator().load_state(saved));
            REQUIRE(latch(session.emulator()) == 3U);
            REQUIRE(session.open_rom(raw.string()));
            REQUIRE(latch(session.emulator()) == 0U);
            RomLoadRequest request;
            request.path = archive.string();
            request.member = "contra.nes";
            request.state_storage.directory = fixture.root / "states";
            auto prepared = prepare_rom(request);
            REQUIRE(prepared);
            REQUIRE(prepared->emulator);
            REQUIRE(latch(*prepared->emulator) == 0U);
            prepared->emulator->step_frame();
            REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
            const auto staged = prepared->emulator->save_state();
            session.adopt_rom(std::move(*prepared));
            REQUIRE(session.emulator().save_state() == staged);
            REQUIRE(latch(session.emulator()) == 3U);
            session.reset();
            REQUIRE(latch(session.emulator()) == 3U);
            session.power_cycle();
            REQUIRE(latch(session.emulator()) == 0U);
            REQUIRE_FALSE(
                std::filesystem::exists(std::filesystem::path(raw).replace_extension(".sav")));
        }
}
TEST_CASE("BxROM WRAM loading preserves battery across raw archived and staged sessions",
          "[rom-source][mapper241][battery]") {
    ArchiveFixture fixture;
    TestDataHome data_home(fixture.root / "data");
    for (bool legacy : {false, true})
        for (bool vertical : {false, true})
            for (bool battery : {false, true})
                for (bool chr_rom : {false, true}) {
                    const auto stem = std::to_string(legacy) + std::to_string(vertical) +
                                      std::to_string(battery) + std::to_string(chr_rom);
                    const auto raw = fixture.root / (stem + ".nes");
                    const auto save = fixture.root / (stem + ".sav");
                    const auto archive = fixture.root / (stem + ".zip");
                    const auto storage = fixture.root / (stem + "-storage");
                    const auto bytes =
                        tests::make_mapper241_rom(legacy, vertical, battery, chr_rom);
                    REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "BxROM fixture"));
                    write_archive(archive, {{"bxrom.nes", bytes}});
                    {
                        EmulationSession session(std::make_unique<platform::NullVideo>(),
                                                 std::make_unique<platform::NullAudio>(),
                                                 std::make_unique<platform::NullInput>());
                        REQUIRE(session.open_rom(raw.string()));
                        session.emulator().step_frame();
                        REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                        session.reset();
                        session.emulator().step_frame();
                        REQUIRE(session.emulator().read_cpu(0x14U) == 0xA7U);
                        session.power_cycle();
                        session.emulator().step_frame();
                        REQUIRE(session.emulator().read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                        REQUIRE(session.close_rom());
                        REQUIRE(std::filesystem::exists(save) == battery);
                        if (battery) {
                            const auto persisted =
                                core::read_binary_file_capped(save.string(), 8192U, "BxROM save");
                            REQUIRE(persisted);
                            REQUIRE(persisted->size() == 8192U);
                            REQUIRE((*persisted)[0] == 0xA7U);
                            REQUIRE((*persisted)[0x1FFDU] == 0x5AU);
                        }
                        REQUIRE(session.open_rom(raw.string()));
                        session.emulator().step_frame();
                        REQUIRE(session.emulator().read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                        RomLoadRequest request;
                        request.path = archive.string();
                        request.member = "bxrom.nes";
                        request.persistence_directory = storage;
                        request.state_storage.directory = fixture.root / "states";
                        auto prepared = prepare_rom(request);
                        REQUIRE(prepared);
                        prepared->emulator->step_frame();
                        REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
                        const auto snapshot = prepared->emulator->save_state();
                        session.adopt_rom(std::move(*prepared));
                        REQUIRE(session.emulator().save_state() == snapshot);
                        REQUIRE(session.close_rom());
                    }
                    const auto archive_save =
                        storage / "battery" / (core::sha256_hex(core::rom_sha256(bytes)) + ".sav");
                    REQUIRE(std::filesystem::exists(archive_save) == battery);
                    for (bool seven_zip : {false, true}) {
                        const auto path = fixture.root / (stem + (seven_zip ? ".7z" : ".zip"));
                        if (seven_zip)
                            write_archive(path, {{"bxrom.nes", bytes}}, true);
                        core::Emulator restored;
                        REQUIRE(load_rom_source(restored, path.string(), "bxrom.nes", {}, storage));
                        restored.step_frame();
                        REQUIRE(restored.read_cpu(0x12U) == 0xC7U);
                        REQUIRE(restored.read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                        const auto before = restored.save_state();
                        auto bad = bytes;
                        bad[6] |= 8U;
                        const auto invalid = fixture.root / "invalid.nes";
                        REQUIRE(core::write_binary_file_atomic(invalid.string(), bad, "invalid"));
                        REQUIRE_FALSE(load_rom_source(restored, invalid.string(), {}, {}, storage));
                        REQUIRE(restored.save_state() == before);
                    }
                    REQUIRE(core::read_binary_file_capped(raw.string(), bytes.size(), "ROM") ==
                            core::Result<std::vector<Byte>>(bytes));
                }
}
TEST_CASE("LPC board profile survives raw archive and staged session loading",
          "[rom-source][mapper241][lpc]") {
    ArchiveFixture fixture;
    TestDataHome data_home(fixture.root / "data");
    for (bool legacy : {false, true})
        for (bool battery : {false, true}) {
            const auto stem = std::to_string(legacy) + std::to_string(battery);
            const auto raw = fixture.root / (stem + ".nes");
            const auto archive = fixture.root / (stem + ".zip");
            const auto storage = fixture.root / (stem + "-storage");
            const auto bytes = tests::make_mapper241_lpc_rom(legacy, true, battery);
            REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "speech fixture"));
            write_archive(archive, {{"speech.nes", bytes}});
            EmulationSession session(std::make_unique<platform::NullVideo>(),
                                     std::make_unique<platform::NullAudio>(),
                                     std::make_unique<platform::NullInput>());
            REQUIRE(session.open_rom(raw.string(), {}, {}, "lpc"));
            session.emulator().step_frame();
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            const auto saved = session.emulator().save_state();
            session.reset();
            session.emulator().step_frame();
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().load_state(saved));
            RomLoadRequest request;
            request.path = archive.string();
            request.member = "speech.nes";
            request.persistence_directory = storage;
            request.board_profile = "lpc";
            request.state_storage.directory = fixture.root / "states";
            auto prepared = prepare_rom(request);
            REQUIRE(prepared);
            prepared->emulator->step_frame();
            prepared->emulator->step_frame();
            REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
            const auto staged = prepared->emulator->save_state();
            REQUIRE(session.emulator().flush_persistent_data());
            session.adopt_rom(std::move(*prepared));
            REQUIRE(session.emulator().save_state() == staged);
            REQUIRE(session.close_rom());
            REQUIRE(std::filesystem::exists(fixture.root / (stem + ".sav")) == battery);
            for (bool seven_zip : {false, true}) {
                const auto path = fixture.root / (stem + (seven_zip ? ".7z" : ".zip"));
                if (seven_zip)
                    write_archive(path, {{"speech.nes", bytes}}, true);
                core::Emulator loaded;
                REQUIRE(load_rom_source(
                    loaded, path.string(), "speech.nes", {}, storage, {}, {}, {}, "lpc"));
                loaded.step_frame();
                loaded.step_frame();
                REQUIRE(loaded.read_cpu(0x12U) == 0xC7U);
                const auto before = loaded.save_state();
                REQUIRE_FALSE(load_rom_source(
                    loaded, path.string(), "speech.nes", {}, storage, {}, {}, {}, "bad-profile"));
                REQUIRE(loaded.save_state() == before);
            }
            request.board_profile = "bad-profile";
            REQUIRE_FALSE(prepare_rom(request));
        }
}
TEST_CASE("Mapper 242 raw archived and staged loading preserve menu pads and battery RPG memory",
          "[rom-source][mapper242]") {
    ArchiveFixture fixture;
    TestDataHome data_home(fixture.root / "data");
    for (unsigned population = 0U; population < 3U; ++population)
        for (bool legacy : {false, true})
            for (Byte pads : {0U, 31U}) {
                const bool battery = population == 1U, et = population == 2U;
                const auto stem =
                    std::to_string(population) + std::to_string(legacy) + std::to_string(pads);
                const auto profile = "menu-" + std::to_string(pads);
                const auto raw = fixture.root / (stem + ".nes"),
                           archive = fixture.root / (stem + ".zip"),
                           save = fixture.root / (stem + ".sav"),
                           storage = fixture.root / (stem + "-storage");
                const auto bytes = tests::make_mapper242_rom(legacy, battery, et, pads, pads == 0U);
                REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "242 fixture"));
                write_archive(archive, {{"board.nes", bytes}});
                {
                    EmulationSession session(std::make_unique<platform::NullVideo>(),
                                             std::make_unique<platform::NullAudio>(),
                                             std::make_unique<platform::NullInput>());
                    REQUIRE(session.open_rom(raw.string(), {}, {}, profile));
                    session.emulator().step_frame();
                    REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                    REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
                    const auto saved = session.emulator().save_state();
                    session.reset();
                    session.emulator().step_frame();
                    REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                    REQUIRE(session.emulator().read_cpu(0x14U) == 0x7BU);
                    session.power_cycle();
                    session.emulator().step_frame();
                    REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                    REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
                    if (battery)
                        REQUIRE(session.emulator().read_cpu(0x15U) == 0xA7U);
                    REQUIRE(session.emulator().load_state(saved));
                    REQUIRE(session.close_rom());
                    REQUIRE(std::filesystem::exists(save) == battery);
                    if (battery) {
                        auto persisted =
                            core::read_binary_file_capped(save.string(), 8192U, "RPG save");
                        REQUIRE(persisted);
                        REQUIRE(persisted->size() == 8192U);
                        REQUIRE(persisted->front() == 0xA7U);
                        REQUIRE(persisted->back() == 0x91U);
                    }
                    REQUIRE(session.open_rom(raw.string(), {}, {}, profile));
                    session.emulator().step_frame();
                    REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                    if (battery)
                        REQUIRE(session.emulator().read_cpu(0x15U) == 0xA7U);
                    RomLoadRequest request;
                    request.path = archive.string();
                    request.member = "board.nes";
                    request.board_profile = profile;
                    request.persistence_directory = storage;
                    request.state_storage.directory = fixture.root / "states";
                    auto prepared = prepare_rom(request);
                    REQUIRE(prepared);
                    prepared->emulator->step_frame();
                    REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
                    const auto staged = prepared->emulator->save_state();
                    REQUIRE(session.emulator().flush_persistent_data());
                    session.adopt_rom(std::move(*prepared));
                    REQUIRE(session.emulator().save_state() == staged);
                    REQUIRE(session.close_rom());
                }
                const auto archive_save =
                    storage / "battery" / (core::sha256_hex(core::rom_sha256(bytes)) + ".sav");
                REQUIRE(std::filesystem::exists(archive_save) == battery);
                for (bool seven_zip : {false, true}) {
                    const auto path = fixture.root / (stem + (seven_zip ? ".7z" : ".zip"));
                    if (seven_zip)
                        write_archive(path, {{"board.nes", bytes}}, true);
                    core::Emulator restored;
                    REQUIRE(load_rom_source(
                        restored, path.string(), "board.nes", {}, storage, {}, {}, {}, profile));
                    restored.step_frame();
                    REQUIRE(restored.read_cpu(0x12U) == 0xC7U);
                    REQUIRE(restored.read_cpu(0x14U) == 0U);
                    if (battery)
                        REQUIRE(restored.read_cpu(0x15U) == 0xA7U);
                    const auto before = restored.save_state();
                    REQUIRE_FALSE(load_rom_source(
                        restored, path.string(), "board.nes", {}, storage, {}, {}, {}, "menu-32"));
                    REQUIRE(restored.save_state() == before);
                    auto invalid = bytes;
                    invalid[6] |= 8U;
                    const auto bad = fixture.root / "bad.nes";
                    REQUIRE(core::write_binary_file_atomic(bad.string(), invalid, "invalid"));
                    REQUIRE_FALSE(load_rom_source(restored, bad.string(), {}, {}, storage));
                    REQUIRE(restored.save_state() == before);
                }
                REQUIRE(core::read_binary_file_capped(raw.string(), bytes.size(), "ROM") ==
                        core::Result<std::vector<Byte>>(bytes));
            }
}
TEST_CASE("Decathlon raw archived and staged loading distinguish soft reset from cold banks",
          "[rom-source][mapper244]") {
    ArchiveFixture fixture;
    for (bool legacy : {false, true})
        for (bool vertical : {false, true}) {
            const auto stem = std::to_string(legacy) + std::to_string(vertical);
            const auto raw = fixture.root / (stem + ".nes"),
                       archive = fixture.root / (stem + ".zip"),
                       storage = fixture.root / (stem + "-storage");
            const auto bytes = tests::make_mapper244_rom(legacy, vertical);
            REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "Decathlon fixture"));
            write_archive(archive, {{"decathlon.nes", bytes}});
            EmulationSession session(std::make_unique<platform::NullVideo>(),
                                     std::make_unique<platform::NullAudio>(),
                                     std::make_unique<platform::NullInput>());
            REQUIRE(session.open_rom(raw.string()));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
            const auto saved = session.emulator().save_state();
            session.reset();
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x14U) == 3U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 7U);
            session.power_cycle();
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
            REQUIRE(session.emulator().load_state(saved));
            REQUIRE(session.open_rom(raw.string()));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
            RomLoadRequest request;
            request.path = archive.string();
            request.member = "decathlon.nes";
            request.persistence_directory = storage;
            request.state_storage.directory = fixture.root / "states";
            auto prepared = prepare_rom(request);
            REQUIRE(prepared);
            prepared->emulator->step_frame();
            REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
            const auto staged = prepared->emulator->save_state();
            REQUIRE(session.emulator().flush_persistent_data());
            session.adopt_rom(std::move(*prepared));
            REQUIRE(session.emulator().save_state() == staged);
            session.reset();
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x14U) == 3U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 7U);
            REQUIRE(session.close_rom());
            for (bool seven_zip : {false, true}) {
                const auto path = fixture.root / (stem + (seven_zip ? ".7z" : ".zip"));
                if (seven_zip)
                    write_archive(path, {{"decathlon.nes", bytes}}, true);
                core::Emulator loaded;
                REQUIRE(load_rom_source(loaded, path.string(), "decathlon.nes", {}, storage));
                loaded.step_frame();
                REQUIRE(loaded.read_cpu(0x12U) == 0xC7U);
                REQUIRE(loaded.read_cpu(0x14U) == 0U);
                const auto before = loaded.save_state();
                REQUIRE_FALSE(load_rom_source(
                    loaded, path.string(), "decathlon.nes", {}, storage, {}, {}, {}, "unknown"));
                REQUIRE(loaded.save_state() == before);
                auto bad = bytes;
                bad[6] |= 2U;
                const auto invalid = fixture.root / "bad.nes";
                REQUIRE(core::write_binary_file_atomic(invalid.string(), bad, "invalid"));
                REQUIRE_FALSE(load_rom_source(loaded, invalid.string(), {}, {}, storage));
                REQUIRE(loaded.save_state() == before);
            }
            REQUIRE_FALSE(std::filesystem::exists(fixture.root / (stem + ".sav")));
            REQUIRE_FALSE(std::filesystem::exists(storage / "battery"));
            REQUIRE(core::read_binary_file_capped(raw.string(), bytes.size(), "ROM") ==
                    core::Result<std::vector<Byte>>(bytes));
        }
}
TEST_CASE("F003 loading preserves battery WRAM and separates soft reset from cold pattern RAM",
          "[rom-source][mapper245]") {
    core::register_builtin_mappers();
    ArchiveFixture fixture;
    TestDataHome data_home(fixture.root / "data");
    for (bool legacy : {false, true})
        for (bool vertical : {false, true}) {
            const auto stem = std::to_string(legacy) + std::to_string(vertical);
            const auto raw = fixture.root / (stem + ".nes"),
                       archive = fixture.root / (stem + ".zip"),
                       save = fixture.root / (stem + ".sav"),
                       storage = fixture.root / (stem + "-storage");
            const auto bytes = tests::make_mapper245_rom(legacy, vertical);
            REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "F003 fixture"));
            write_archive(archive, {{"f003.nes", bytes}});
            EmulationSession session(std::make_unique<platform::NullVideo>(),
                                     std::make_unique<platform::NullAudio>(),
                                     std::make_unique<platform::NullInput>());
            REQUIRE(session.open_rom(raw.string()));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
            session.reset();
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x14U) == 0xA7U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 0x5AU);
            session.power_cycle();
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x14U) == 0xA7U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
            REQUIRE(session.close_rom());
            auto persisted = core::read_binary_file_capped(save.string(), 8192U, "F003 save");
            REQUIRE(persisted);
            REQUIRE(persisted->size() == 8192U);
            REQUIRE(persisted->front() == 0xA7U);
            REQUIRE(persisted->back() == 0x91U);
            REQUIRE(session.open_rom(raw.string()));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x14U) == 0xA7U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
            RomLoadRequest request;
            request.path = archive.string();
            request.member = "f003.nes";
            request.persistence_directory = storage;
            auto prepared = prepare_rom(request);
            REQUIRE(prepared);
            prepared->emulator->step_frame();
            REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
            const auto staged = prepared->emulator->save_state();
            REQUIRE(session.emulator().flush_persistent_data());
            session.adopt_rom(std::move(*prepared));
            REQUIRE(session.emulator().save_state() == staged);
            REQUIRE(session.close_rom());
            const auto archive_save =
                storage / "battery" / (core::sha256_hex(core::rom_sha256(bytes)) + ".sav");
            REQUIRE(std::filesystem::exists(archive_save));
            for (bool seven_zip : {false, true}) {
                const auto path = fixture.root / (stem + (seven_zip ? ".7z" : ".zip"));
                if (seven_zip)
                    write_archive(path, {{"f003.nes", bytes}}, true);
                core::Emulator loaded;
                REQUIRE(load_rom_source(loaded, path.string(), "f003.nes", {}, storage));
                loaded.power_on();
                loaded.step_frame();
                REQUIRE(loaded.read_cpu(0x12U) == 0xC7U);
                REQUIRE(loaded.read_cpu(0x14U) == 0xA7U);
                REQUIRE(loaded.read_cpu(0x15U) == 0U);
                const auto before = loaded.save_state();
                REQUIRE_FALSE(load_rom_source(
                    loaded, path.string(), "f003.nes", {}, storage, {}, {}, {}, "unknown"));
                REQUIRE(loaded.save_state() == before);
                auto invalid = bytes;
                invalid[6] |= 8U;
                const auto bad = fixture.root / "bad.nes";
                REQUIRE(core::write_binary_file_atomic(bad.string(), invalid, "invalid F003"));
                REQUIRE_FALSE(load_rom_source(loaded, bad.string(), {}, {}, storage));
                REQUIRE(loaded.save_state() == before);
            }
            REQUIRE(core::read_binary_file_capped(raw.string(), bytes.size(), "ROM") ==
                    core::Result<std::vector<Byte>>(bytes));
        }
}
TEST_CASE("G0151 loading preserves narrow battery RAM and distinguishes retained latches from cold "
          "defaults",
          "[rom-source][mapper246]") {
    core::register_builtin_mappers();
    ArchiveFixture fixture;
    TestDataHome data_home(fixture.root / "data");
    for (bool legacy : {false, true})
        for (bool vertical : {false, true}) {
            const auto stem = std::to_string(legacy) + std::to_string(vertical);
            const auto raw = fixture.root / (stem + ".nes"),
                       archive = fixture.root / (stem + ".zip"),
                       save = fixture.root / (stem + ".sav"),
                       storage = fixture.root / (stem + "-storage");
            const auto bytes = tests::make_mapper246_rom(legacy, vertical);
            REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "G0151 fixture"));
            write_archive(archive, {{"g0151.nes", bytes}});
            EmulationSession session(std::make_unique<platform::NullVideo>(),
                                     std::make_unique<platform::NullAudio>(),
                                     std::make_unique<platform::NullInput>());
            REQUIRE(session.open_rom(raw.string()));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x14U) == 63U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 255U);
            session.reset();
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x14U) == 32U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 15U);
            REQUIRE(session.emulator().read_cpu(0x16U) == 0xA7U);
            session.power_cycle();
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
            REQUIRE(session.emulator().read_cpu(0x16U) == 0xA7U);
            REQUIRE(session.emulator().read_cpu(0x14U) == 63U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 255U);
            REQUIRE(session.close_rom());
            auto persisted = core::read_binary_file_capped(save.string(), 2048U, "G0151 save");
            REQUIRE(persisted);
            REQUIRE(persisted->size() == 2048U);
            REQUIRE(persisted->front() == 0xA7U);
            REQUIRE(persisted->back() == 0x91U);
            REQUIRE(session.open_rom(raw.string()));
            session.emulator().step_frame();
            REQUIRE(session.emulator().read_cpu(0x14U) == 63U);
            REQUIRE(session.emulator().read_cpu(0x15U) == 255U);
            REQUIRE(session.emulator().read_cpu(0x16U) == 0xA7U);
            RomLoadRequest request;
            request.path = archive.string();
            request.member = "g0151.nes";
            request.persistence_directory = storage;
            auto prepared = prepare_rom(request);
            REQUIRE(prepared);
            prepared->emulator->step_frame();
            REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
            const auto staged = prepared->emulator->save_state();
            REQUIRE(session.emulator().flush_persistent_data());
            session.adopt_rom(std::move(*prepared));
            REQUIRE(session.emulator().save_state() == staged);
            REQUIRE(session.close_rom());
            const auto archive_save =
                storage / "battery" / (core::sha256_hex(core::rom_sha256(bytes)) + ".sav");
            REQUIRE(std::filesystem::exists(archive_save));
            for (bool seven_zip : {false, true}) {
                const auto path = fixture.root / (stem + (seven_zip ? ".7z" : ".zip"));
                if (seven_zip)
                    write_archive(path, {{"g0151.nes", bytes}}, true);
                core::Emulator loaded;
                REQUIRE(load_rom_source(loaded, path.string(), "g0151.nes", {}, storage));
                loaded.power_on();
                loaded.step_frame();
                REQUIRE(loaded.read_cpu(0x12U) == 0xC7U);
                REQUIRE(loaded.read_cpu(0x14U) == 63U);
                REQUIRE(loaded.read_cpu(0x15U) == 255U);
                REQUIRE(loaded.read_cpu(0x16U) == 0xA7U);
                const auto before = loaded.save_state();
                REQUIRE_FALSE(load_rom_source(
                    loaded, path.string(), "g0151.nes", {}, storage, {}, {}, {}, "unknown"));
                REQUIRE(loaded.save_state() == before);
                auto invalid = bytes;
                invalid[6] |= 8U;
                const auto bad = fixture.root / "bad.nes";
                REQUIRE(core::write_binary_file_atomic(bad.string(), invalid, "invalid G0151"));
                REQUIRE_FALSE(load_rom_source(loaded, bad.string(), {}, {}, storage));
                REQUIRE(loaded.save_state() == before);
            }
            REQUIRE(core::read_binary_file_capped(raw.string(), bytes.size(), "ROM") ==
                    core::Result<std::vector<Byte>>(bytes));
            core::Emulator running;
            REQUIRE(load_rom_source(running, raw.string()));
            running.power_on();
            running.step_frame();
            const auto before = running.save_state();
            REQUIRE(core::write_binary_file_atomic(
                save.string(), std::vector<core::Byte>(2049U), "oversized G0151 save"));
            // Startup imports are best effort; explicit imports report the size failure.
            REQUIRE_FALSE(running.load_battery_ram(save.string()));
            REQUIRE(running.save_state() == before);
        }
}
TEST_CASE("Waixing VRC4 loading preserves WRAM and volatile mixed CHR reset policies",
          "[rom-source][mapper252]") {
    core::register_builtin_mappers();
    ArchiveFixture fixture;
    TestDataHome data_home(fixture.root / "data");
    for (bool legacy : {false, true})
        for (bool battery : {false, true})
            for (bool vertical : {false, true}) {
                const auto stem =
                    std::to_string(legacy) + std::to_string(battery) + std::to_string(vertical);
                const auto raw = fixture.root / (stem + ".nes"),
                           archive = fixture.root / (stem + ".zip"),
                           save = fixture.root / (stem + ".sav"),
                           storage = fixture.root / (stem + "-storage");
                const auto bytes = tests::make_mapper252_rom(legacy, battery, vertical);
                REQUIRE(
                    core::write_binary_file_atomic(raw.string(), bytes, "Waixing VRC4 fixture"));
                write_archive(archive, {{"vrc4.nes", bytes}});
                EmulationSession session(std::make_unique<platform::NullVideo>(),
                                         std::make_unique<platform::NullAudio>(),
                                         std::make_unique<platform::NullInput>());
                REQUIRE(session.open_rom(raw.string()));
                session.emulator().step_frame();
                REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
                REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
                session.reset();
                session.emulator().step_frame();
                REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                REQUIRE(session.emulator().read_cpu(0x14U) == 0xA7U);
                REQUIRE(session.emulator().read_cpu(0x15U) == 0x5AU);
                session.power_cycle();
                session.emulator().step_frame();
                REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                REQUIRE(session.emulator().read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
                REQUIRE(session.close_rom());
                REQUIRE(std::filesystem::exists(save) == battery);
                if (battery) {
                    auto persisted =
                        core::read_binary_file_capped(save.string(), 8192U, "Waixing save");
                    REQUIRE(persisted);
                    REQUIRE(persisted->size() == 8192U);
                    REQUIRE(persisted->front() == 0xA7U);
                    REQUIRE(persisted->back() == 0x91U);
                }
                REQUIRE(session.open_rom(raw.string()));
                session.emulator().step_frame();
                REQUIRE(session.emulator().read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
                RomLoadRequest request;
                request.path = archive.string();
                request.member = "vrc4.nes";
                request.persistence_directory = storage;
                auto prepared = prepare_rom(request);
                REQUIRE(prepared);
                prepared->emulator->step_frame();
                REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
                const auto staged = prepared->emulator->save_state();
                REQUIRE(session.emulator().flush_persistent_data());
                session.adopt_rom(std::move(*prepared));
                REQUIRE(session.emulator().save_state() == staged);
                REQUIRE(session.close_rom());
                const auto archive_save =
                    storage / "battery" / (core::sha256_hex(core::rom_sha256(bytes)) + ".sav");
                REQUIRE(std::filesystem::exists(archive_save) == battery);
                for (bool seven_zip : {false, true}) {
                    const auto path = fixture.root / (stem + (seven_zip ? ".7z" : ".zip"));
                    if (seven_zip)
                        write_archive(path, {{"vrc4.nes", bytes}}, true);
                    core::Emulator loaded;
                    REQUIRE(load_rom_source(loaded, path.string(), "vrc4.nes", {}, storage));
                    loaded.power_on();
                    loaded.step_frame();
                    REQUIRE(loaded.read_cpu(0x12U) == 0xC7U);
                    REQUIRE(loaded.read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                    REQUIRE(loaded.read_cpu(0x15U) == 0U);
                    const auto before = loaded.save_state();
                    REQUIRE_FALSE(load_rom_source(
                        loaded, path.string(), "vrc4.nes", {}, storage, {}, {}, {}, "unknown"));
                    REQUIRE(loaded.save_state() == before);
                    auto invalid = bytes;
                    invalid[6] |= 8U;
                    const auto bad = fixture.root / "bad.nes";
                    REQUIRE(core::write_binary_file_atomic(
                        bad.string(), invalid, "invalid Waixing VRC4"));
                    REQUIRE_FALSE(load_rom_source(loaded, bad.string(), {}, {}, storage));
                    REQUIRE(loaded.save_state() == before);
                }
                REQUIRE(core::read_binary_file_capped(raw.string(), bytes.size(), "ROM") ==
                        core::Result<std::vector<Byte>>(bytes));
                if (battery) {
                    core::Emulator running;
                    REQUIRE(load_rom_source(running, raw.string()));
                    running.power_on();
                    running.step_frame();
                    const auto before = running.save_state();
                    REQUIRE(core::write_binary_file_atomic(save.string(),
                                                           std::vector<core::Byte>(8193U),
                                                           "oversized Waixing VRC4 save"));
                    // Startup imports are best effort; explicit imports report the size failure.
                    REQUIRE_FALSE(running.load_battery_ram(save.string()));
                    REQUIRE(running.save_state() == before);
                }
            }
}
TEST_CASE("Waixing 253 loading preserves fixed and relocated CHR decoder profiles",
          "[rom-source][mapper253]") {
    core::register_builtin_mappers();
    ArchiveFixture fixture;
    TestDataHome data_home(fixture.root / "data");
    for (bool dynamic : {false, true})
        for (bool legacy : {false, true})
            for (bool battery : {false, true})
                for (bool vertical : {false, true}) {
                    const auto stem = std::to_string(dynamic) + std::to_string(legacy) +
                                      std::to_string(battery) + std::to_string(vertical);
                    const auto profile = dynamic ? "f009s" : "fixed";
                    const auto raw = fixture.root / (stem + ".nes"),
                               archive = fixture.root / (stem + ".zip"),
                               save = fixture.root / (stem + ".sav"),
                               storage = fixture.root / (stem + "-storage");
                    const auto bytes =
                        tests::make_mapper253_rom(legacy, battery, vertical, dynamic);
                    REQUIRE(core::write_binary_file_atomic(
                        raw.string(), bytes, "Waixing VRC4 fixture"));
                    write_archive(archive, {{"vrc4.nes", bytes}});
                    EmulationSession session(std::make_unique<platform::NullVideo>(),
                                             std::make_unique<platform::NullAudio>(),
                                             std::make_unique<platform::NullInput>());
                    REQUIRE(session.open_rom(raw.string(), {}, {}, profile));
                    session.emulator().step_frame();
                    REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                    REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
                    REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
                    session.reset();
                    session.emulator().step_frame();
                    REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                    REQUIRE(session.emulator().read_cpu(0x14U) == 0xA7U);
                    REQUIRE(session.emulator().read_cpu(0x15U) == 0x5AU);
                    session.power_cycle();
                    session.emulator().step_frame();
                    REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                    REQUIRE(session.emulator().read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                    REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
                    REQUIRE(session.close_rom());
                    REQUIRE(std::filesystem::exists(save) == battery);
                    if (battery) {
                        auto persisted =
                            core::read_binary_file_capped(save.string(), 8192U, "Waixing save");
                        REQUIRE(persisted);
                        REQUIRE(persisted->size() == 8192U);
                        REQUIRE(persisted->front() == 0xA7U);
                        REQUIRE(persisted->back() == 0x91U);
                    }
                    REQUIRE(session.open_rom(raw.string(), {}, {}, profile));
                    session.emulator().step_frame();
                    REQUIRE(session.emulator().read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                    REQUIRE(session.emulator().read_cpu(0x15U) == 0U);
                    RomLoadRequest request;
                    request.path = archive.string();
                    request.member = "vrc4.nes";
                    request.board_profile = profile;
                    request.persistence_directory = storage;
                    auto prepared = prepare_rom(request);
                    REQUIRE(prepared);
                    prepared->emulator->step_frame();
                    REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
                    const auto staged = prepared->emulator->save_state();
                    REQUIRE(session.emulator().flush_persistent_data());
                    session.adopt_rom(std::move(*prepared));
                    REQUIRE(session.emulator().save_state() == staged);
                    REQUIRE(session.close_rom());
                    const auto archive_save =
                        storage / "battery" / (core::sha256_hex(core::rom_sha256(bytes)) + ".sav");
                    REQUIRE(std::filesystem::exists(archive_save) == battery);
                    for (bool seven_zip : {false, true}) {
                        const auto path = fixture.root / (stem + (seven_zip ? ".7z" : ".zip"));
                        if (seven_zip)
                            write_archive(path, {{"vrc4.nes", bytes}}, true);
                        core::Emulator loaded;
                        REQUIRE(load_rom_source(
                            loaded, path.string(), "vrc4.nes", {}, storage, {}, {}, {}, profile));
                        loaded.power_on();
                        loaded.step_frame();
                        REQUIRE(loaded.read_cpu(0x12U) == 0xC7U);
                        REQUIRE(loaded.read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                        REQUIRE(loaded.read_cpu(0x15U) == 0U);
                        const auto before = loaded.save_state();
                        REQUIRE_FALSE(load_rom_source(
                            loaded, path.string(), "vrc4.nes", {}, storage, {}, {}, {}, "unknown"));
                        REQUIRE(loaded.save_state() == before);
                        auto invalid = bytes;
                        invalid[6] |= 8U;
                        const auto bad = fixture.root / "bad.nes";
                        REQUIRE(core::write_binary_file_atomic(
                            bad.string(), invalid, "invalid Waixing VRC4"));
                        REQUIRE_FALSE(load_rom_source(loaded, bad.string(), {}, {}, storage));
                        REQUIRE(loaded.save_state() == before);
                    }
                    REQUIRE(core::read_binary_file_capped(raw.string(), bytes.size(), "ROM") ==
                            core::Result<std::vector<Byte>>(bytes));
                    if (battery) {
                        core::Emulator running;
                        REQUIRE(load_rom_source(
                            running, raw.string(), {}, {}, {}, {}, {}, {}, profile));
                        running.power_on();
                        running.step_frame();
                        const auto before = running.save_state();
                        REQUIRE(core::write_binary_file_atomic(save.string(),
                                                               std::vector<core::Byte>(8193U),
                                                               "oversized Waixing VRC4 save"));
                        // Startup imports are best effort; explicit imports report the size
                        // failure.
                        REQUIRE_FALSE(running.load_battery_ram(save.string()));
                        REQUIRE(running.save_state() == before);
                    }
                }
}
TEST_CASE("Pikachu 254 loading preserves protected raw WRAM across archives and sessions",
          "[rom-source][mapper254]") {
    core::register_builtin_mappers();
    ArchiveFixture fixture;
    TestDataHome data_home(fixture.root / "data");
    for (bool legacy : {false, true})
        for (bool battery : {false, true})
            for (bool vertical : {false, true}) {
                const auto stem =
                    std::to_string(legacy) + std::to_string(battery) + std::to_string(vertical);
                const auto raw = fixture.root / (stem + ".nes"),
                           archive = fixture.root / (stem + ".zip"),
                           save = fixture.root / (stem + ".sav"),
                           storage = fixture.root / (stem + "-storage");
                const auto bytes = tests::make_mapper254_rom(legacy, battery, vertical);
                REQUIRE(core::write_binary_file_atomic(raw.string(), bytes, "Pikachu Y2K fixture"));
                write_archive(archive, {{"pikachu.nes", bytes}});
                EmulationSession session(std::make_unique<platform::NullVideo>(),
                                         std::make_unique<platform::NullAudio>(),
                                         std::make_unique<platform::NullInput>());
                REQUIRE(session.open_rom(raw.string()));
                session.emulator().step_frame();
                REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                REQUIRE(session.emulator().read_cpu(0x14U) == 0U);
                REQUIRE(session.emulator().read_cpu(0x15U) == 0x80U);
                session.reset();
                session.emulator().step_frame();
                REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                REQUIRE(session.emulator().read_cpu(0x14U) == 0xA7U);
                REQUIRE(session.emulator().read_cpu(0x15U) == 0x27U);
                session.power_cycle();
                session.emulator().step_frame();
                REQUIRE(session.emulator().read_cpu(0x12U) == 0xC7U);
                REQUIRE(session.emulator().read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                REQUIRE(session.emulator().read_cpu(0x15U) == (battery ? 0x27U : 0x80U));
                REQUIRE(session.close_rom());
                REQUIRE(std::filesystem::exists(save) == battery);
                if (battery) {
                    auto persisted =
                        core::read_binary_file_capped(save.string(), 8192U, "Pikachu save");
                    REQUIRE(persisted);
                    REQUIRE(persisted->size() == 8192U);
                    REQUIRE(persisted->front() == 0xA7U);
                    REQUIRE(persisted->back() == 0x91U);
                }
                REQUIRE(session.open_rom(raw.string()));
                session.emulator().step_frame();
                REQUIRE(session.emulator().read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                REQUIRE(session.emulator().read_cpu(0x15U) == (battery ? 0x27U : 0x80U));
                RomLoadRequest request;
                request.path = archive.string();
                request.member = "pikachu.nes";
                request.persistence_directory = storage;
                auto prepared = prepare_rom(request);
                REQUIRE(prepared);
                prepared->emulator->step_frame();
                REQUIRE(prepared->emulator->read_cpu(0x12U) == 0xC7U);
                const auto staged = prepared->emulator->save_state();
                REQUIRE(session.emulator().flush_persistent_data());
                session.adopt_rom(std::move(*prepared));
                REQUIRE(session.emulator().save_state() == staged);
                REQUIRE(session.close_rom());
                const auto archive_save =
                    storage / "battery" / (core::sha256_hex(core::rom_sha256(bytes)) + ".sav");
                REQUIRE(std::filesystem::exists(archive_save) == battery);
                for (bool seven_zip : {false, true}) {
                    const auto path = fixture.root / (stem + (seven_zip ? ".7z" : ".zip"));
                    if (seven_zip)
                        write_archive(path, {{"pikachu.nes", bytes}}, true);
                    core::Emulator loaded;
                    REQUIRE(load_rom_source(
                        loaded, path.string(), "pikachu.nes", {}, storage, {}, {}, {}));
                    loaded.power_on();
                    loaded.step_frame();
                    REQUIRE(loaded.read_cpu(0x12U) == 0xC7U);
                    REQUIRE(loaded.read_cpu(0x14U) == (battery ? 0xA7U : 0U));
                    REQUIRE(loaded.read_cpu(0x15U) == (battery ? 0x27U : 0x80U));
                    const auto before = loaded.save_state();
                    REQUIRE_FALSE(load_rom_source(
                        loaded, path.string(), "pikachu.nes", {}, storage, {}, {}, {}, "unknown"));
                    REQUIRE(loaded.save_state() == before);
                    auto invalid = bytes;
                    invalid[6] |= 8U;
                    const auto bad = fixture.root / "bad.nes";
                    REQUIRE(core::write_binary_file_atomic(
                        bad.string(), invalid, "invalid Pikachu Y2K"));
                    REQUIRE_FALSE(load_rom_source(loaded, bad.string(), {}, {}, storage));
                    REQUIRE(loaded.save_state() == before);
                }
                REQUIRE(core::read_binary_file_capped(raw.string(), bytes.size(), "ROM") ==
                        core::Result<std::vector<Byte>>(bytes));
                if (battery) {
                    core::Emulator running;
                    REQUIRE(load_rom_source(running, raw.string(), {}, {}, {}, {}, {}, {}));
                    running.power_on();
                    running.step_frame();
                    const auto before = running.save_state();
                    REQUIRE(core::write_binary_file_atomic(save.string(),
                                                           std::vector<core::Byte>(8193U),
                                                           "oversized Pikachu Y2K save"));
                    // Startup imports are best effort; explicit imports report the size
                    // failure.
                    REQUIRE_FALSE(running.load_battery_ram(save.string()));
                    REQUIRE(running.save_state() == before);
                }
            }
}

TEST_CASE("App loading rejects unfitted New Star ROM sizes without replacing a running mapper 225",
          "[rom-source][mapper225][mapper255]") {
    core::register_builtin_mappers();
    ArchiveFixture fixture;
    TestDataHome data_home(fixture.root / "data");
    for (bool legacy : {false, true})
        for (bool vertical : {false, true}) {
            const auto bytes = tests::make_mapper225_rom(legacy, vertical);
            const auto valid_path = fixture.root / "canonical.nes";
            REQUIRE(
                core::write_binary_file_atomic(valid_path.string(), bytes, "mapper 225 fixture"));
            core::Emulator live;
            REQUIRE(load_rom_source(live, valid_path.string()));
            live.power_on();
            live.step_frame();
            REQUIRE(live.read_cpu(0x12U) == 0xD5U);
            const auto before = live.save_state();
            auto duplicate = bytes;
            duplicate[6] |= 0xE0U;
            duplicate[7] |= 0x10U;
            for (unsigned format = 0U; format < 3U; ++format) {
                const auto path = fixture.root / (format == 0U   ? "duplicate.nes"
                                                  : format == 1U ? "duplicate.zip"
                                                                 : "duplicate.7z");
                if (format == 0U)
                    REQUIRE(core::write_binary_file_atomic(
                        path.string(), duplicate, "mapper 255 fixture"));
                else
                    write_archive(path, {{"duplicate.nes", duplicate}}, format == 2U);
                const auto original =
                    core::read_binary_file_capped(path.string(), 4194304U, "source");
                REQUIRE(original);
                const auto member = format == 0U ? "" : "duplicate.nes";
                auto loaded = load_rom_source(live, path.string(), member);
                REQUIRE_FALSE(loaded);
                REQUIRE(loaded.error().find("Unsupported discrete PRG/CHR ROM population") !=
                        std::string::npos);
                REQUIRE(live.save_state() == before);
                RomLoadRequest request;
                request.path = path.string();
                request.member = member;
                auto prepared = prepare_rom(request);
                REQUIRE_FALSE(prepared);
                REQUIRE(prepared.error().find("Unsupported discrete PRG/CHR ROM population") !=
                        std::string::npos);
                REQUIRE(live.save_state() == before);
                REQUIRE(core::read_binary_file_capped(path.string(), 4194304U, "source") ==
                        original);
                REQUIRE_FALSE(
                    std::filesystem::exists(std::filesystem::path(path).replace_extension(".sav")));
            }
            REQUIRE(core::read_binary_file_capped(
                        valid_path.string(), bytes.size(), "canonical source") ==
                    core::Result<std::vector<Byte>>(bytes));
        }
}

} // namespace
} // namespace mapperbus::app
