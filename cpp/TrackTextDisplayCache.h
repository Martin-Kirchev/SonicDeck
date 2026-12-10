#pragma once

#include <string>

class TrackTextDisplayCache {

  public:
    bool matches(const std::string& trackTitle, const std::string& artistNames) const {

        return displayedTrackTitle == trackTitle && displayedArtistNames == artistNames;

    }

    void update(const std::string& trackTitle, const std::string& artistNames) {

        displayedTrackTitle = trackTitle;

        displayedArtistNames = artistNames;

    }

    void clear() {

        displayedTrackTitle.clear();

        displayedArtistNames.clear();

    }

  private:
    std::string displayedTrackTitle;

    std::string displayedArtistNames;

};
