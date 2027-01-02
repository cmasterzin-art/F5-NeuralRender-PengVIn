// What a report must not say: f5_report.h.
#include "f5_report.h"
#include <cassert>
using F5Report::Clean;
int main()
{
    assert(Clean("/home/ana/x ana", "/home/ana", "ana") == "~/x user");
    assert(Clean("banana ana_2 ana.", "/home/ana", "ana") == "banana user_2 user."); // whole words only
    assert(Clean("/var/home/ana/x", "/var/home/ana", "ana") == "~/x");
    assert(Clean("/run/media/ana/Jogos", "/home/ana", "ana") == "/run/media/user/Jogos");
    assert(Clean("/home/anabela/x", "/home/ana", "ana") == "/home/anabela/x"); // another's folder is not ours cut short
    assert(Clean("Ana.cube ana2.cube ANA_film.cube mariana.cube", "/home/ana", "ana") == "user.cube user2.cube user_film.cube mariana.cube");
    assert(Clean("/home/ana2/x", "/home/ana", "ana") == "/home/user2/x");
    assert(Clean("text", "", "") == "text"); assert(Clean("a/b", "/", "") == "a/b");
}
