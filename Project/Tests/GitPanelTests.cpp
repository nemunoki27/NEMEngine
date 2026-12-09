#include "GitPanelTests.h"
#include "TestFixtures.h"

#include <Engine/Editor/Git/GitConflictDocument.h>
#include <Engine/Editor/Git/GitRepository.h>
#include <Engine/Editor/Git/GitWorkspaceGuard.h>
#include <Engine/Core/Assets/Database/AssetDatabase.h>
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>

#include <fstream>
#include <iostream>

bool NEMTests::TestGitPanelWorkflow() {

	using namespace Engine;
	TestDirectory fixture("GitPanel");
	const auto root = fixture.GetPath();
	const auto work = root / "work";
	std::filesystem::create_directory(work);
	auto run = [](const std::filesystem::path& dir, std::vector<std::string> args, const std::string& input = "") {
		args.insert(args.begin(), {"-c", "core.hooksPath=NUL", "-c", "commit.gpgSign=false"});
		auto result = GitCommand::Run(dir, args, input);
		if (result.exitCode) std::cerr << result.error << '\n';
		return result;
	};
	if (run(work, {"init", "-b", "main"}).exitCode ||
		run(work, {"config", "user.name", "NEM Test"}).exitCode ||
		run(work, {"config", "user.email", "test@example.invalid"}).exitCode ||
		run(work, {"config", "core.autocrlf", "false"}).exitCode) return false;

	std::string binary(131072, '\0');
	binary[65536] = static_cast<char>(0xff);
	auto blob = run(work, {"hash-object", "-w", "--stdin"}, binary);
	if (blob.exitCode) return false;
	blob.output.erase(blob.output.find_last_not_of("\r\n") + 1);
	if (run(work, {"cat-file", "blob", blob.output}).output != binary) return false;

	const std::string name = "素材 [1].txt";
	const auto file = work / Algorithm::PathFromUTF8(name);
	const std::string middle = "\n2\n3\n4\n5\n6\n7\n8\n9\n10\n";
	std::ofstream(file, std::ios::binary) << "first" << middle << "last\n";
	if (run(work, {"add", "--", name}).exitCode || run(work, {"commit", "-m", "first"}).exitCode) return false;
	const auto project = work / "Project" / "Sandbox";
	std::filesystem::create_directories(project);
	GitRepository parent;
	if (parent.Read(project).exitCode || !std::filesystem::equivalent(parent.root, work)) return false;
	const auto linked = root / "linked";
	if (run(work, {"worktree", "add", "--detach", Algorithm::PathToUTF8(linked), "HEAD"}).exitCode) return false;
	GitRepository worktree;
	if (worktree.Read(linked).exitCode || !std::filesystem::equivalent(worktree.root, linked) ||
		std::filesystem::equivalent(worktree.gitDirectory, worktree.commonDirectory) ||
		!std::filesystem::equivalent(worktree.commonDirectory, parent.commonDirectory)) return false;
	std::ofstream(file, std::ios::binary) << "changed" << middle << "other\n";
	GitRepository repo;
	if (repo.Read(work).exitCode || repo.branch != "main" || repo.changes.size() != 1 ||
		repo.changes.front().path != name) return false;
	GitFileDiff diff;
	const auto& change = repo.changes.front();
	if (diff.Read(work, change, false).exitCode || diff.hunks.size() != 2 ||
		diff.ApplyHunk(work, change, 0).exitCode || !diff.ApplyHunk(work, change, 1).exitCode) return false;
	if (run(work, {"commit", "-m", "first hunk"}).exitCode ||
		run(work, {"show", "HEAD:" + name}).output != "changed" + middle + "last\n") return false;
	if (run(work, {"stash", "push", "-m", "remaining hunk"}).exitCode ||
		run(work, {"stash", "pop"}).exitCode || run(work, {"commit", "-am", "second hunk"}).exitCode) return false;

	if (run(root, {"init", "--bare", "-b", "main", "remote.git"}).exitCode ||
		run(work, {"remote", "add", "origin", Algorithm::PathToUTF8(root / "remote.git")}).exitCode ||
		run(work, {"push", "-u", "origin", "main"}).exitCode ||
		run(root, {"clone", "--", "remote.git", "clone"}).exitCode) return false;
	const auto clone = root / "clone";
	std::ofstream(clone / "extra.txt") << "remote";
	if (run(clone, {"add", "--", "extra.txt"}).exitCode ||
		run(clone, {"-c", "user.name=NEM Test", "-c", "user.email=test@example.invalid", "commit", "-m", "remote"}).exitCode ||
		run(clone, {"push"}).exitCode || run(work, {"pull", "--ff-only"}).exitCode ||
		!std::filesystem::exists(work / "extra.txt")) return false;

	if (run(work, {"switch", "-c", "feature"}).exitCode) return false;
	std::ofstream(file, std::ios::binary) << "incoming\n";
	if (run(work, {"commit", "-am", "incoming"}).exitCode || run(work, {"switch", "main"}).exitCode) return false;
	std::ofstream(file, std::ios::binary) << "current\n";
	if (run(work, {"commit", "-am", "current"}).exitCode ||
		GitCommand::Run(work, {"merge", "feature"}).exitCode != 1) return false;
	GitRepository pending;
	if (pending.Read(work).exitCode || pending.operation != "merge" || pending.conflicts.size() != 1) return false;
	GitWorkspaceGuard::DiscoverConflicts(work);
	AssetDatabase database;
	GitWorkspaceGuard::ApplyConflictFilter(database);
	if (!GitWorkspaceGuard::IsConflicted(file) || !database.IsPathDeferred(file.wstring() + L".meta") ||
		database.IsPathDeferred(work / "unrelated.scene.json")) return false;
	auto conflict = GitConflictDocument::Load(work, name);
	if (!conflict.editable || conflict.regions.size() != 1) {
		std::cerr << conflict.error << '\n';
		return false;
	}
	conflict.regions.front().result = "combined\n";
	conflict.regions.front().resolved = true;
	if (conflict.Resolve(GitConflictResolution::Edited).exitCode || run(work, {"merge", "--continue"}).exitCode ||
		run(work, {"show", "HEAD:" + name}).output != "combined\n") return false;
	GitWorkspaceGuard::DiscoverConflicts(work);
	GitWorkspaceGuard::ApplyConflictFilter(database);
	if (GitWorkspaceGuard::HasConflicts() || database.IsPathDeferred(file)) return false;

	const auto scene = AssetID::New();
	const auto other = AssetID::New();
	const auto scenePath = root / "test.scene.json";
	std::ofstream(scenePath) << "{}";
	GitWorkspaceGuard::StartCapture();
	GitWorkspaceGuard::TrackDocumentFile(scene, scenePath);
	GitWorkspaceGuard::TrackDocumentFile(other, file);
	if (GitWorkspaceGuard::CanSave(database, scene)) return false;
	std::filesystem::remove(scenePath);
	GitWorkspaceGuard::End();
	if (!GitWorkspaceGuard::NeedsReload(scene) || GitWorkspaceGuard::CanSave(database, scene) ||
		GitWorkspaceGuard::NeedsReload(other)) return false;
	GitWorkspaceGuard::MarkLoaded(scene);
	if (!GitWorkspaceGuard::CanSave(database, scene)) return false;
	GitWorkspaceGuard::Reset();
	GitRepository clean;
	return !clean.Read(work).exitCode && clean.changes.empty() && clean.operation.empty();
}
