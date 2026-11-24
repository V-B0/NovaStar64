/**
 * @file ControllerPak.hpp
 * @brief A Controller Pak (memory card): 32 KB of save data in a controller's slot, kept in a file.
 *
 * The file is the plain 32768-byte image most emulators use (.mpk), so a pak can be copied between them. A pak
 * with no file yet starts blank (all zero); the game offers to format it, as it would a new card on real hardware.
 */
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <fstream>
#include <string>

class ControllerPak {
public:
    static constexpr uint32_t kSize = 0x8000;

    /// Opens the pak's file, creating it blank when there is none. An empty path keeps the pak in memory only.
    /// Returns false when the file could not be made (the pak then works but is not saved).
    bool Open(const std::string& path);
    [[nodiscard]] bool IsOpen() const { return m_open; }

    /// The 32-byte block at `address` (a multiple of 32). The pak controller's own registers, from 0x8000 up,
    /// read as zero and ignore writes: they select a bank of larger paks, and this one has a single bank.
    void Read(uint32_t address, uint8_t* data) const;
    void Write(uint32_t address, const uint8_t* data);

    [[nodiscard]] const std::array<uint8_t, kSize>& Data() const { return m_data; }

private:
    std::array<uint8_t, kSize> m_data{};
    std::fstream m_file;
    bool m_open = false;
};
