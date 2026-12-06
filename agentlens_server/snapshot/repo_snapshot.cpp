#include "repo_snapshot.h"
#include "../github/commit.h"
#include "../../utils/time_utils.h"

using namespace std;

RepoSnapshot::RepoSnapshot(const std::string& name, 
                           const std::string& sha,
                           const std::chrono::system_clock::time_point& fetchDate,
                           const std::chrono::system_clock::time_point& committerDate) :
    m_name(name), m_sha(sha), m_date(fetchDate), m_committer_date(committerDate)
{
}