#include "repo_snapshot.h"
#include "../github/commit.h"
#include "../../utils/time_utils.h"

using namespace std;

RepoSnapshot::RepoSnapshot(const std::string& name, 
                           const std::string& sha,
                           const std::chrono::system_clock::time_point& fetchDate,
                           const std::chrono::system_clock::time_point& committerDate,
                           bool fetchComplete) :
    m_name(name), m_sha(sha), m_date(fetchDate), m_committerDate(committerDate),
    m_fetchComplete(fetchComplete), m_commits(std::nullopt)
{
}