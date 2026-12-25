#include "config_files.h"

#include <iostream>
#include <array>
#include <algorithm>
#include <string_view>

ConfigFileCollection findConfigs(const std::filesystem::path& root)
{
    // Collect every file first, then classify them all at once.
    std::vector<std::filesystem::path> files;
    std::set<std::filesystem::path> symlinks;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) 
    {
        // is_regular_file() follows links, so a link to a file counts as a file.
        if (entry.is_regular_file()) 
        {
            files.push_back(entry.path().lexically_relative(root));
            if (entry.is_symlink())
                symlinks.insert(files.back());
        }
    }
    const std::map<std::filesystem::path, ClassifiedConfig> classified = classifyConfigs(files);

    ConfigFileCollection configs;
    for (const auto& [relativePath, config] : classified)
    {
        if (symlinks.count(relativePath) > 0)
        {
            // A link's size is the length of the path it points to.
            const std::string target = std::filesystem::read_symlink(root / relativePath).string();
            ConfigFile link(relativePath, config.type, target.size(), true, config.writtenFor, config.readBy);
            link.setSymlinkTarget(target);
            configs.addConfig(link);
        }
        else
        {
            configs.addConfig({relativePath, config.type, std::filesystem::file_size(root / relativePath),
                               false, config.writtenFor, config.readBy});
        }
    }
    return configs;
}

void ConfigFileCollection::print() const
{
    for (const auto& config : configs) 
    {
        std::cout << "Config File: " << config.getPath() << " type: " << toString(config.getType()) << '\n';
    }
    std::cout << std::endl;
}

// Lets nlohmann::json convert a ConfigFile (and std::vector<ConfigFile>) automatically.
void to_json(nlohmann::json& j, const ConfigFile& f)
{
    j = nlohmann::json{
        {"path", f.getPath().string()},
        {"type", std::string(toString(f.getType()))},
        {"size", f.getSize()},
        {"symlink", f.isSymlink()},
        {"written_for", agentNames(f.getWrittenFor())},
        {"read_by", agentNames(f.getReadBy())},
        {"blob_sha", f.getBlobSha()},
        {"symlink_target", f.getSymlinkTarget()}
    };
}

// Reads a list of agent names, e.g. "read_by": ["Claude", "Copilot"]. A missing key is
// no agents; anything else that is not a list of known names is an error (nullopt).
static std::optional<Agents> agentsFromJson(const nlohmann::json& entry, const std::string& key)
{
    Agents agents = 0;
    if (!entry.contains(key))
        return agents;
    if (!entry[key].is_array())
        return std::nullopt;

    for (const auto& name : entry[key])
    {
        if (!name.is_string())
            return std::nullopt;
        std::optional<Agents> agent = agentFromString(name.get<std::string>());
        if (!agent)
            return std::nullopt;
        agents |= *agent;
    }
    return agents;
}

std::optional<ConfigFileCollection> from_json(const nlohmann::json& j)
{
    if (!j.is_array())
        return std::nullopt;

    ConfigFileCollection collection;
    for (const auto& entry : j)
    {
        if (!entry.is_object() ||
            !entry.contains("path") || !entry["path"].is_string() ||
            !entry.contains("type") || !entry["type"].is_string() ||
            !entry.contains("size") || !entry["size"].is_number_unsigned()) 
            return std::nullopt;

        auto type = configTypeFromString(entry["type"].get<std::string>());
        if (!type)
            return std::nullopt;

        // A missing "symlink" reads as false.
        bool symlink = false;
        if (entry.contains("symlink"))
        {
            if (!entry["symlink"].is_boolean())
                return std::nullopt;
            symlink = entry["symlink"].get<bool>();
        }

        // Missing agent fields read as no agents.
        std::optional<Agents> writtenFor = agentsFromJson(entry, "written_for");
        std::optional<Agents> readBy = agentsFromJson(entry, "read_by");
        if (!writtenFor || !readBy)
            return std::nullopt;

        // A missing "blob_sha" reads as unknown ("").
        std::string blobSha;
        if (entry.contains("blob_sha"))
        {
            if (!entry["blob_sha"].is_string())
                return std::nullopt;
            blobSha = entry["blob_sha"].get<std::string>();
        }

        ConfigFile config(entry["path"].get<std::string>(), *type, entry["size"].get<std::uintmax_t>(),
                          symlink, *writtenFor, *readBy, blobSha);

        // A missing "symlink_target" reads as unknown ("").
        if (entry.contains("symlink_target"))
        {
            if (!entry["symlink_target"].is_string())
                return std::nullopt;
            config.setSymlinkTarget(entry["symlink_target"].get<std::string>());
        }
        collection.addConfig(config);
    }
    return collection;
}
