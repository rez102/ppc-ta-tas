#include <cassert>
#include <iostream>
#include <sstream>
#include "movie.h"

using namespace puyotas;

int main() {
    std::istringstream ss("# seed=4CF5\nD 3\n>D\n_\n<L\nR\n");
    Movie m = parse_movie(ss);
    assert(m.seed.has_value() && *m.seed == 0x4CF5);
    assert(m.frames.size() == 7);
    assert(m.frames[3] == (CMD_RIGHT | CMD_DOWN));
    assert(m.frames[5] == (CMD_LEFT | CMD_TURNL));
    assert(check_physical_tap_constraints(m).ok());
    std::cout << "OK\n";
    return 0;
}
