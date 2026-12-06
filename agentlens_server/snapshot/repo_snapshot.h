#pragma once

#include <string>
#include <chrono>
#include "../../agentlens_core/agent_configs/config_files.h"

// Forward declarations
struct GitHubCommit;

class RepoSnapshot
{
public:
    RepoSnapshot(const std::string& name, 
                 const std::string& sha,
                 const std::chrono::system_clock::time_point& fetchDate,
                 const std::chrono::system_clock::time_point& committerDate);

    void setConfigFileCollection(const ConfigFileCollection&& collection) { m_configFiles = collection; }
    void setCommits(const std::vector<GitHubCommit>&& commits) { m_commits = commits; }
    const std::string& getName() const {return m_name;}
    const std::string& getSha() const {return m_sha;}
    const std::chrono::system_clock::time_point& getFetchDate() const { return m_date; }
    const std::chrono::system_clock::time_point& getCommitterDate() const { return m_committer_date; }
    const std::vector<GitHubCommit>& getCommits() const {return m_commits;}
    const ConfigFileCollection& getConfigFiles() const {return m_configFiles; }

private:
    std::string m_name;
    std::string m_sha; // branch identifier
    std::chrono::system_clock::time_point m_date; // fetch date
    std::chrono::system_clock::time_point m_committer_date; // committer date on the branch

    std::vector<GitHubCommit> m_commits;
    ConfigFileCollection m_configFiles;

};
