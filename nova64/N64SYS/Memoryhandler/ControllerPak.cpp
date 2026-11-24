/**
 * @file ControllerPak.cpp
 * @brief ControllerPak: loading the file, serving 32-byte reads and writes, writing each change through.
 */
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ControllerPak.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>

bool ControllerPak::Open(const std::string& path) {
    m_data.fill(0);
    m_file.close();
    m_file.clear();
    m_open = true;
    if (path.empty()) return true;

    std::error_code ec;
    const std::filesystem::path p(path);
    if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);

    // An existing image is read as it is; a longer one (some tools add a header or a second card) gives its
    // first 32 KB.
    {
        std::ifstream in(path, std::ios::binary);
        if (in) {
            in.read(reinterpret_cast<char*>(m_data.data()), static_cast<std::streamsize>(m_data.size()));
        } else {
            std::ofstream create(path, std::ios::binary);
            if (!create) return false;
            create.write(reinterpret_cast<const char*>(m_data.data()), static_cast<std::streamsize>(m_data.size()));
        }
    }
    m_file.open(path, std::ios::in | std::ios::out | std::ios::binary);
    return m_file.is_open();
}

void ControllerPak::Read(uint32_t address, uint8_t* data) const {
    if (address + 32 <= kSize) std::memcpy(data, m_data.data() + address, 32);
    else std::memset(data, 0, 32);
}

void ControllerPak::Write(uint32_t address, const uint8_t* data) {
    if (address + 32 > kSize) return;
    std::memcpy(m_data.data() + address, data, 32);
    if (m_file.is_open()) {
        m_file.seekp(address);
        m_file.write(reinterpret_cast<const char*>(data), 32);
        m_file.flush();
    }
}
