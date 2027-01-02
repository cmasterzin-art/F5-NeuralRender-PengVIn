#pragma once
// "Create report": a text file in F5's folder for the player to attach to an issue. Nothing is sent anywhere. SPDX-License-Identifier: GPL-3.0-only
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
namespace F5Report
{
// The player's folder becomes ~, their name `user`, in any case, unless it is part of a longer word (digits and _ end one: a file named after them). tests/report_test.cpp
inline std::string Clean(std::string text, std::string_view home, std::string_view user)
{
    const auto letter = [](char c) { return std::isalpha((unsigned char) c) || (unsigned char) c > 127; };
    const auto word = [&](char c) { return letter(c) || std::isdigit((unsigned char) c) || c == '_' || c == '-' || c == '.'; }; // of a folder's name
    const auto same = [](char a, char b) { return std::tolower((unsigned char) a) == std::tolower((unsigned char) b); };
    const auto swap = [&](std::string_view from, std::string_view to, bool name)
    {
        for (size_t at = 0;;)
        {
            at = name ? size_t(std::search(text.begin() + at, text.end(), from.begin(), from.end(), same) - text.begin()) : text.find(from, at);
            if (at >= text.size()) return;
            const size_t end = at + from.size();
            if ((name && at && letter(text[at - 1])) || (end < text.size() && (name ? letter(text[end]) : word(text[end])))) { at = end; continue; }
            text.replace(at, from.size(), to); at += to.size();
        }
    };
    while (home.size() > 1 && home.back() == '/') home.remove_suffix(1);
    if (home.size() > 1) swap(home, "~", false);
    if (!user.empty()) swap(user, "user", true);
    return text;
}
void Keep(std::string line);                                    // one of F5-METER's; the last 20 are kept
void Driver(std::string line);                                  // the card's driver, when the device is new
std::optional<std::filesystem::path> Write(std::string& error); // the file's name, or why there is none
}
