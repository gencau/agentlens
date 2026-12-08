#pragma once

#include <string>
#include <chrono>
#include <utility>
#include "../../agentlens_core/agent_configs/config_files.h"
#include "../github/commit.h"

class RepoSnapshot
{
public:
    RepoSnapshot(const std::string& name, 
                 const std::string& sha,
                 const std::chrono::system_clock::time_point& fetchDate,
                 const std::chrono::system_clock::time_point& committerDate, 
                 bool fetchComplete);

    void setConfigFileCollection(ConfigFileCollection&& collection) { m_configFiles = std::move(collection); }
    void setCommits(CommitCollection&& commits) { m_commits = std::move(commits); m_hasCommits = true; }
    const std::string& getName() const {return m_name;}
    const std::string& getSha() const {return m_sha;}
    const std::chrono::system_clock::time_point& getFetchDate() const { return m_date; }
    const std::chrono::system_clock::time_point& getCommitterDate() const { return m_committerDate; }
    bool getFetchComplete() const { return m_fetchComplete; }

    // Whether commits were fetched for this snapshot.
    bool hasCommits() const { return m_hasCommits; }
    const CommitCollection& getCommits() const {return m_commits;}
    const ConfigFileCollection& getConfigFiles() const {return m_configFiles; }

private:
    std::string m_name;
    std::string m_sha; // branch identifier
    std::chrono::system_clock::time_point m_date; // fetch date
    std::chrono::system_clock::time_point m_committerDate;
    bool m_fetchComplete;

    CommitCollection m_commits;
    bool m_hasCommits = false;   // set by setCommits
    ConfigFileCollection m_configFiles;

};
