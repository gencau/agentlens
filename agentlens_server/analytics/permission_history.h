#pragma once

#include "../../agentlens_core/analytics/permissions.h"
#include "../github/commit.h"

// Distinct earlier commits touching current permission files, oldest first.
std::vector<GitHubCommit> permissionRevisions(const ConfigFileCollection& files,
                                             const CommitCollection& history, const std::string& head);

// Compare declared decisions on the same subjects in two complete snapshots.
nlohmann::json permissionChanges(const RepoPermissions& before, const RepoPermissions& after);
