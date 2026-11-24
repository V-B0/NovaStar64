/**
 * @file ControllerPakTest.cpp
 * @brief Tests of the Controller Pak (N64SYS/Memoryhandler/ControllerPak): a new pak is a blank 32 KB file, writes
 *        are kept in the file at once and found again, and the pak controller's registers above 0x8000 read zero.
 */
#include "../N64SYS/Memoryhandler/ControllerPak.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace {

int g_failures = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #condition);                                         \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

std::filesystem::path Folder() {
    const auto folder = std::filesystem::temp_directory_path() / "novastar64-pak-test";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    return folder;
}

void ANewPakIsABlankFile() {
    const auto path = (Folder() / "Saves" / "Game.mpk").string(); // the folder does not exist yet
    ControllerPak pak;
    CHECK(pak.Open(path));
    CHECK(pak.IsOpen());
    CHECK(std::filesystem::file_size(path) == ControllerPak::kSize);
    uint8_t block[32];
    std::memset(block, 0xAA, sizeof(block));
    pak.Read(0x0100, block);
    for (uint8_t b : block) CHECK(b == 0);
}

void WritesAreKeptAndFoundAgain() {
    const auto path = (Folder() / "Game.mpk").string();
    uint8_t block[32], back[32];
    for (int i = 0; i < 32; ++i) block[i] = static_cast<uint8_t>(i * 7 + 1);
    {
        ControllerPak pak;
        CHECK(pak.Open(path));
        pak.Write(0x0300, block);
        pak.Write(0x7FE0, block); // the last block
        pak.Read(0x0300, back);
        CHECK(std::memcmp(block, back, 32) == 0);
        // On disk already, with the pak still open: a crash loses nothing
        std::ifstream in(path, std::ios::binary);
        in.seekg(0x0300);
        in.read(reinterpret_cast<char*>(back), 32);
        CHECK(std::memcmp(block, back, 32) == 0);
    }
    ControllerPak again;
    CHECK(again.Open(path));
    again.Read(0x7FE0, back);
    CHECK(std::memcmp(block, back, 32) == 0);
    again.Read(0x0320, back);
    for (uint8_t b : back) CHECK(b == 0); // the neighbours were left alone
    CHECK(std::filesystem::file_size(path) == ControllerPak::kSize);
}

void RegistersAboveTheCardReadZero() {
    ControllerPak pak; // in memory only
    CHECK(pak.Open(""));
    uint8_t block[32], back[32];
    std::memset(block, 0x5A, sizeof(block));
    pak.Write(0x8000, block); // a bank select: ignored
    pak.Write(0xC000, block);
    std::memset(back, 0xFF, sizeof(back));
    pak.Read(0x8000, back);
    for (uint8_t b : back) CHECK(b == 0);
    pak.Read(0x7FE0, back);
    for (uint8_t b : back) CHECK(b == 0); // nothing leaked into the card
}

void ALongerImageGivesItsFirst32K() {
    const auto path = (Folder() / "Long.mpk").string();
    {
        std::ofstream out(path, std::ios::binary);
        std::string data(ControllerPak::kSize + 4096, '\x11');
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
    }
    ControllerPak pak;
    CHECK(pak.Open(path));
    uint8_t back[32];
    pak.Read(0x0000, back);
    CHECK(back[0] == 0x11 && back[31] == 0x11);
    pak.Read(0x7FE0, back);
    CHECK(back[0] == 0x11);
}

void ASaveFileTooShortIsPaddedWithZero() {
    const auto path = (Folder() / "Short.mpk").string();
    {
        std::ofstream out(path, std::ios::binary);
        out.write("\x22\x22\x22\x22", 4);
    }
    ControllerPak pak;
    CHECK(pak.Open(path));
    uint8_t back[32];
    pak.Read(0, back);
    CHECK(back[0] == 0x22 && back[3] == 0x22 && back[4] == 0);
}

} // namespace

int main() {
    ANewPakIsABlankFile();
    WritesAreKeptAndFoundAgain();
    RegistersAboveTheCardReadZero();
    ALongerImageGivesItsFirst32K();
    ASaveFileTooShortIsPaddedWithZero();
    if (g_failures == 0) std::printf("ControllerPak: all tests passed\n");
    return g_failures == 0 ? 0 : 1;
}
