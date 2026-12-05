// Quick movie: a film for right now from a sentence ("something short and funny from the 90s", "a scary one").
// The sentence is read here (genres, decades, length, how good, seen or not, other words); the server is asked
// for films that fit and the best of them, a little at random, is offered with a line saying why.
#pragma once

#include <set>
#include <string>
#include <vector>

#include "finstack/media.hpp"

namespace finstack::quick_movie {

struct Ask {
    std::vector<std::string> genres;  // the server's own genre names
    std::vector<int> years;           // empty: any year
    int minMinutes = 0, maxMinutes = 0;
    double minRating = 0;             // the community rating, 0..10
    bool rewatch = false;             // films already seen may come up
    bool kids = false;                // family ratings only
    std::vector<std::string> words;   // anything else, looked for in names and overviews

    // What was understood, for the reply: "a short comedy from the 90s".
    std::string summary() const;
};

// Reads the sentence. serverGenres: the genres the server's films have (only those are asked for).
Ask parse(const std::string& text, const std::vector<std::string>& serverGenres, int thisYear);

// How well a film fits (higher is better), or a negative number when it doesn't. liked: genres the person picked.
// jitter (0..1) keeps the same sentence from always giving the same film.
double score(const Ask& a, const MediaItem& m, const std::set<std::string>& liked, double jitter);

// A film's series, for spotting later parts: "Dune: Part Two" and "Dune" are both "dune", "The Avengers" and
// "Avengers: Endgame" both "avengers", "Toy Story 3" is "toy story". "" when there's nothing to go on.
std::string franchise(const std::string& name);

// The line offered with the film: "How about The Mask (1994)? A 101-minute comedy, rated 6.9."
std::string reply(const Ask& a, const MediaItem& m);

} // namespace finstack::quick_movie
