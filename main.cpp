#include <iostream>
#include <filesystem>
#include <vector>
#include <algorithm>

namespace fs = std::filesystem;

enum class FileType 
{
    DIRECTORY,
    REGULAR_FILE,
    OTHER
};

static std::vector<std::string> agentConfigFiles = {
    "AGENTS.md",
    "CLAUDE.md",
    "GEMINI.md"
};

bool isAgentConfig(const fs::path& p) 
{
    if (fs::is_regular_file(p)) 
    {
        std::string filename = p.filename().string();
        if (std::find(agentConfigFiles.begin(), agentConfigFiles.end(), filename) != agentConfigFiles.end()) 
        {
            return true;
        }
    }
    return false;
}

static void printOne(const fs::path& p, FileType type, size_t depth = 0, char dash = '-') {
    // Add number of dashes based on depth
    std::string indentation(depth, dash);
    if (depth > 0) 
    {
        std::cout << indentation << " ";
    }

    switch (type) 
    {
        case FileType::DIRECTORY:
            std::cout << "[DIR]  " << p.filename() << '\n';
            break;
        case FileType::REGULAR_FILE:
            std::cout << "[FILE] " << p.filename() << '\n';
            if (isAgentConfig(p)) 
            {
                std::cout << indentation << "       (This is an agent config file)" << '\n';
            }
            break;
        case FileType::OTHER:
            std::cout << "[OTHER] " << p.filename() << '\n';
            break;
    }
}

static void printContents(const fs::path& p, size_t depth = 0, char dash = '-') {

    if (!fs::is_directory(p)) 
    {
        std::cerr << "Error: " << p << " is not a directory." << std::endl;
        return;
    }

    // We pass it the start and end of the directory iterator here
    std::vector<fs::directory_entry> entries(fs::directory_iterator(p), fs::directory_iterator{});
    std::sort(entries.begin(), entries.end());

    for (const auto& entry : entries)
    {
        if (entry.is_directory()) 
        {
            printOne(entry.path(), FileType::DIRECTORY, depth, dash);
            printContents(entry.path(), depth + 1, dash);
        } 
        else if (entry.is_regular_file()) 
        {
            printOne(entry.path(), FileType::REGULAR_FILE, depth, dash);
        }
        else 
        {
            printOne(entry.path(), FileType::OTHER, depth, dash);
        }
    }
}

static void readDirectory(const std::string& directory) 
{
    size_t depth = 0;
    char dash = '-';
    fs::path p = directory;
    if (fs::exists(p)) 
    {
        std::cout << "Directory exists." << '\n';

        // Directory contents
        std::cout << "Contents of directory " << p.filename() << ":" << '\n';
        printContents(p, depth, dash);
        std::cout << std::endl;    
    } 
    else 
    {
        std::cout << "Directory does not exist." << std::endl;
    }
}

int main(int argc, char* argv[]) {
    std::string directory{};
    if (argc > 1) {
        directory = argv[1];
    } 
    else 
    {
        std::cout << "Enter the directory path: ";
        std::getline(std::cin, directory);
    }

    readDirectory(directory);

    return 0;
}