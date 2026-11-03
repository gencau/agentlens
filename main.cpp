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

static void printOne(const fs::path& p, FileType type, unsigned int depth = 0, char dash = '-') {
    // Add number of dashes based on depth
    std::string indentation(depth, dash);
    if (depth > 0) 
    {
        std::cout << indentation << " ";
    }

    switch (type) 
    {
        case FileType::DIRECTORY:
            std::cout << "[DIR]  " << p.filename() << std::endl;
            break;
        case FileType::REGULAR_FILE:
            std::cout << "[FILE] " << p.filename() << std::endl;
            break;
        case FileType::OTHER:
            std::cout << "[OTHER] " << p.filename() << std::endl;
            break;
    }
}

static void printContents(const fs::path& p, unsigned int depth = 0, char dash = '-') {

    if (!fs::is_directory(p)) 
    {
        printOne(p, FileType::OTHER, depth, dash);
        return;
    }

    // We pass it the start and end of the directory iterator here
    std::vector<fs::directory_entry> entries(fs::directory_iterator(p), fs::directory_iterator{});
    std::sort(entries.begin(), entries.end());
    FileType type = FileType::OTHER;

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
    unsigned int depth = 0;
    char dash = '-';
    fs::path p = directory;
    if (fs::exists(p)) 
    {
        std::cout << "Directory exists." << std::endl;

        // Directory contents
        std::cout << "Contents of directory " << p.filename() << ":" << std::endl;
        printContents(p, depth, dash);    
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