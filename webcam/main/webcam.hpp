// Copyright 2026 Kyosuke Inoue
// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

// One JPEG from the camera. The first 4 bytes are the frame number (little endian), so the
// buffer can be sent to the browser as it is.
struct Frame {
    static constexpr size_t HEADER = 4;
    uint8_t *data;
    size_t size; // with header
    uint32_t seq;
    Frame(uint32_t seq, size_t jpeg_size);
    ~Frame();
    Frame(const Frame &) = delete;
    const uint8_t *jpeg() const { return data + HEADER; }
    size_t jpeg_size() const { return size - HEADER; }
};
using FramePtr = std::shared_ptr<Frame>;

// The newest value and a counter. Readers that are too slow skip values.
template <typename T>
class Latest {
    std::mutex m_mutex;
    T m_value{};
    uint32_t m_version = 0;

public:
    void set(T value)
    {
        std::lock_guard lock(m_mutex);
        std::swap(m_value, value); // the old value is freed after the lock
        m_version++;
    }
    // True if there is a value newer than `version`.
    bool get(T &value, uint32_t &version)
    {
        std::lock_guard lock(m_mutex);
        if (version == m_version)
            return false;
        value = m_value;
        version = m_version;
        return true;
    }
};

inline Latest<FramePtr> g_frame;
inline Latest<std::string> g_detections; // JSON
inline std::atomic<uint32_t> g_camera_frames{0};
inline std::atomic<bool> g_camera_on{false};

void camera_start();
void detector_start();
void network_start();
