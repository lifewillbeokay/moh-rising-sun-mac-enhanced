#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace classic {
struct Options {
    std::filesystem::path resources;
    std::filesystem::path support;
    std::filesystem::path temporary;
    unsigned smoke_seconds = 0;
    bool verify_only = false;
    bool enhanced = false;
};

void wake_for_probe();
void install_menu(const std::vector<std::filesystem::path> &discs);
void insert_disc(const std::filesystem::path &path);
void verify(const std::filesystem::path &image, int number, const Options &options);
int run(const std::vector<std::filesystem::path> &discs, const Options &options);
} // namespace classic
