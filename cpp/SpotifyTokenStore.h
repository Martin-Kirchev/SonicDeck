#pragma once

#include <string>

namespace SpotifyTokenStore {

void save(const std::string& refreshToken);

std::string load();

void remove();

} // namespace SpotifyTokenStore
