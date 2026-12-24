#pragma once
#include <cctype>
#include <cstdint>
#include <istream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace puyotas {

// Matches esports/simulator/src/controller.rs bit layout:
//   bit 0 (0x01): Left  (<)
//   bit 1 (0x02): Right (>)
//   bit 2 (0x04): Up    (unused)
//   bit 3 (0x08): Down  (D)
//   bit 4 (0x10): Rotate Left  (L)
//   bit 5 (0x20): Rotate Right (R)
constexpr uint8_t CMD_LEFT  = 0x01;
constexpr uint8_t CMD_RIGHT = 0x02;
constexpr uint8_t CMD_DOWN  = 0x08;
constexpr uint8_t CMD_TURNL = 0x10;
constexpr uint8_t CMD_TURNR = 0x20;

struct Movie {
    std::optional<uint16_t> seed;
    std::vector<uint8_t> frames;
};

struct PhysicalCheck {
    size_t consecutive_left = 0;
    size_t consecutive_right = 0;
    size_t consecutive_turn_l = 0;
    size_t consecutive_turn_r = 0;
    size_t first_violation_frame = 0;

    bool ok() const {
        return consecutive_left == 0 && consecutive_right == 0 &&
               consecutive_turn_l == 0 && consecutive_turn_r == 0;
    }
};

inline std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

inline bool parse_hex16(const std::string& s, uint16_t& out) {
    std::string t = trim(s);
    if (t.rfind("0x", 0) == 0 || t.rfind("0X", 0) == 0) t = t.substr(2);
    if (t.empty() || t.size() > 4) return false;
    uint32_t v = 0;
    for (char c : t) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
        v <<= 4;
        if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
        else v |= static_cast<uint32_t>(c - 'A' + 10);
    }
    out = static_cast<uint16_t>(v);
    return true;
}

inline uint8_t parse_command_token(const std::string& tok, size_t line_no) {
    if (tok == "_") return 0;
    uint8_t m = 0;
    for (char raw : tok) {
        char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
        switch (c) {
            case '<':
                if (m & (CMD_LEFT | CMD_RIGHT))
                    throw std::runtime_error("line " + std::to_string(line_no) + ": duplicate horizontal move");
                m |= CMD_LEFT;
                break;
            case '>':
                if (m & (CMD_LEFT | CMD_RIGHT))
                    throw std::runtime_error("line " + std::to_string(line_no) + ": duplicate horizontal move");
                m |= CMD_RIGHT;
                break;
            case 'D':
            case 'V':
                if (m & CMD_DOWN)
                    throw std::runtime_error("line " + std::to_string(line_no) + ": duplicate down");
                m |= CMD_DOWN;
                break;
            case 'L':
                if (m & (CMD_TURNL | CMD_TURNR))
                    throw std::runtime_error("line " + std::to_string(line_no) + ": duplicate turn");
                m |= CMD_TURNL;
                break;
            case 'R':
                if (m & (CMD_TURNL | CMD_TURNR))
                    throw std::runtime_error("line " + std::to_string(line_no) + ": duplicate turn");
                m |= CMD_TURNR;
                break;
            default:
                throw std::runtime_error("line " + std::to_string(line_no) + ": invalid command char '" + std::string(1, raw) + "'");
        }
    }
    return m;
}

inline Movie parse_movie(std::istream& in) {
    Movie movie;
    std::string raw_line;
    size_t line_no = 0;
    while (std::getline(in, raw_line)) {
        ++line_no;
        // Check for "# seed=XXXX" metadata comment before stripping comments
        std::string trimmed = trim(raw_line);
        if (!trimmed.empty() && trimmed[0] == '#') {
            std::string body = trim(trimmed.substr(1));
            if (body.rfind("seed=", 0) == 0 || body.rfind("SEED=", 0) == 0 ||
                body.rfind("seed:", 0) == 0 || body.rfind("SEED:", 0) == 0) {
                uint16_t s = 0;
                if (parse_hex16(body.substr(5), s)) movie.seed = s;
            }
            continue;
        }
        size_t hash = raw_line.find('#');
        if (hash != std::string::npos) raw_line.resize(hash);
        std::string line = trim(raw_line);
        if (line.empty()) continue;

        // Optional explicit "seed=XXXX" header line before any frames
        if (movie.frames.empty()) {
            if (line.rfind("seed=", 0) == 0 || line.rfind("SEED=", 0) == 0 ||
                line.rfind("seed:", 0) == 0 || line.rfind("SEED:", 0) == 0) {
                uint16_t s = 0;
                if (!parse_hex16(line.substr(5), s)) {
                    throw std::runtime_error("line " + std::to_string(line_no) + ": invalid seed");
                }
                movie.seed = s;
                continue;
            }
            // Bare 4-hex-digit seed line (e.g. "4CF5") if not a valid command token
            if (line.size() == 4) {
                uint16_t s = 0;
                if (parse_hex16(line, s)) {
                    movie.seed = s;
                    continue;
                }
            }
        }

        // Split into command token and optional repeat count (e.g. "D 20" or "_ 10")
        size_t sp = 0;
        while (sp < line.size() && !std::isspace(static_cast<unsigned char>(line[sp]))) ++sp;
        std::string tok = line.substr(0, sp);
        uint8_t mask = parse_command_token(tok, line_no);

        size_t repeat = 1;
        if (sp < line.size()) {
            std::string rest = trim(line.substr(sp));
            if (!rest.empty()) {
                size_t pos = 0;
                unsigned long n = std::stoul(rest, &pos, 10);
                if (pos != rest.size() || n == 0 || n > 1000000) {
                    throw std::runtime_error("line " + std::to_string(line_no) + ": invalid repeat count");
                }
                repeat = static_cast<size_t>(n);
            }
        }
        for (size_t i = 0; i < repeat; ++i) movie.frames.push_back(mask);
    }
    if (movie.frames.empty()) {
        throw std::runtime_error("movie has 0 frames");
    }
    return movie;
}

inline PhysicalCheck check_physical_tap_constraints(const Movie& movie) {
    PhysicalCheck r{};
    uint8_t prev = 0;
    for (size_t i = 0; i < movie.frames.size(); ++i) {
        uint8_t cur = movie.frames[i];
        auto mark = [&](size_t& cnt) {
            if (r.ok()) r.first_violation_frame = i;
            ++cnt;
        };
        if ((prev & CMD_LEFT) && (cur & CMD_LEFT)) mark(r.consecutive_left);
        if ((prev & CMD_RIGHT) && (cur & CMD_RIGHT)) mark(r.consecutive_right);
        if ((prev & CMD_TURNL) && (cur & CMD_TURNL)) mark(r.consecutive_turn_l);
        if ((prev & CMD_TURNR) && (cur & CMD_TURNR)) mark(r.consecutive_turn_r);
        prev = cur;
    }
    return r;
}

}  // namespace puyotas
