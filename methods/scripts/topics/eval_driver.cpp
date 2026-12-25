// Classifies every <id>.md file of a folder with findTopics() and prints one JSON object:
// {"<id>": <FileTopics as JSON>, ...}. Only needs topics.cpp (see run.sh).
#include "analytics/topics.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "usage: eval_driver <folder of .md files>\n";
        return 1;
    }

    nlohmann::json all = nlohmann::json::object();
    for (const auto& entry : std::filesystem::directory_iterator(argv[1]))
    {
        if (entry.path().extension() != ".md")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        all[entry.path().stem().string()] = findTopics(text.str());
    }
    std::cout << all.dump() << "\n";
    return 0;
}
