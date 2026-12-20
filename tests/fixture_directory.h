#pragma once

#include "test_framework.h"
#include <chrono>
#include <exception>
#include <filesystem>
#include <stdexcept>

namespace test
{
// Declare before the store so its destructor closes all files first.
class FixtureDirectory
{
    const int m_initial_failures = FailureCount();

    static std::filesystem::path Create(const std::string& prefix)
    {
        if (prefix.empty() || prefix.find_first_not_of("abcdefghijklmnopqrstuvwxyz-") != std::string::npos)
            throw std::invalid_argument("Invalid fixture directory prefix");
        const auto parent = std::filesystem::absolute("artifacts/test-runs");
        std::filesystem::create_directories(parent);
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int i = 0; i < 100; ++i)
        {
            const auto candidate = parent / (prefix + "-" + std::to_string(stamp) + "-" + std::to_string(i));
            if (std::filesystem::create_directory(candidate)) return candidate;
        }
        throw std::runtime_error("Could not reserve a unique test directory");
    }

  public:
    const std::filesystem::path path;
    explicit FixtureDirectory(const std::string& prefix) : path(Create(prefix)) {}
    FixtureDirectory(const FixtureDirectory&) = delete;
    FixtureDirectory& operator=(const FixtureDirectory&) = delete;

    ~FixtureDirectory()
    {
        if (FailureCount() != m_initial_failures || std::uncaught_exceptions())
        {
            std::fprintf(stderr, "Retained failed fixture: %s\n", path.string().c_str());
            return;
        }
        std::error_code error;
        std::filesystem::remove_all(path, error);
        if (error)
            std::fprintf(stderr, "Fixture cleanup failed for %s: %s\n", path.string().c_str(), error.message().c_str());
    }
};
} // namespace test
