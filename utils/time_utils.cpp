#include <ctime>
#include <iomanip>
#include <sstream>

#include "time_utils.h"

using namespace std;

optional<chrono::system_clock::time_point> fromIsoUtc(const string &s)
{
    tm utc{};
    istringstream in(s);
    in >> get_time(&utc, "%Y-%m-%dT%H:%M:%S");
    if (in.fail() || in.get() != 'Z' || in.peek() != EOF)
        return nullopt;

    time_t t = timegm(&utc);   // fields are UTC; mktime would treat them as local time
    if (t == -1)
        return nullopt;
    return chrono::system_clock::from_time_t(t);
}

string toIsoUtc(chrono::system_clock::time_point tp)
{
    time_t t = chrono::system_clock::to_time_t(tp);
    tm utc{};
    gmtime_r(&t, &utc);                       // UTC, not local time (gmtime_s on Windows)
    char buf[sizeof "2026-12-05T13:20:09Z"];
    strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buf;
}