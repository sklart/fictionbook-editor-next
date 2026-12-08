#pragma once

#include "ScriptDescriptor.h"
#include <vector>

namespace FbeScripts
{
struct ScriptIdentity
{
	CString uid;
	CString relativePath;
	CString fingerprint;
	CString name;
};

struct ScriptIdentityCandidate
{
    CString relativePath;
    CString fingerprint;
};

constexpr unsigned __int64 ScriptFingerprintSeed = 1469598103934665603ULL;
unsigned __int64 UpdateScriptFingerprint(unsigned __int64 hash, const BYTE* bytes, size_t count);
CString FormatScriptFingerprint(unsigned __int64 hash);
std::vector<size_t> MatchScriptIdentities(const std::vector<ScriptIdentity>& identities,
    const std::vector<ScriptIdentityCandidate>& scripts);

// Keeps script identity out of .js files and out of the registry.  Missing
// records are deliberately retained so toolbar and hotkey references can
// reconnect when a script returns.
class ScriptRegistry
{
public:
	ScriptRegistry();
	bool Load();
	bool Resolve(std::vector<ScriptDescriptor>& items);
	const ScriptIdentity* FindByUid(const CString& uid) const;
	const ScriptIdentity* FindByPath(const CString& relativePath) const;

private:
	CString FilePath() const;
	bool Save() const;
	CString Fingerprint(const CString& path) const;
	CString NewUid() const;
	std::vector<ScriptIdentity> m_identities;
};
}
