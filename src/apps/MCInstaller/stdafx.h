#pragma once

// The shared installer's own precompiled header: what MCCore's signed files and key list (MCSignedFile.cpp and the rest,
// listed in MCInstaller.vcxproj) use of the standard library, and nothing of the game's. Found before MCCore's stdafx.h
// (the project's include folders), so a shared source that came to need the game's headers fails this build.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
