#include "stdafx.h"
#include "update/MCKeyList.h"
#include "update/MCUpdateJson.h"

namespace
{
    using namespace MCUpdateJson;
    using namespace MCReleaseFile;

    constexpr std::string_view FormatKey = "format";
    constexpr std::string_view IssueKey = "issue";
    constexpr std::string_view ReleaseKeysKey = "releaseKeys";
    constexpr std::string_view LowestReleaseKey = "lowestRelease";
    constexpr std::string_view EpochKey = "epoch";
    /// <summary>The most release keys a list may name.</summary>
    constexpr size_t MaxReleaseKeys = 8;
}

std::expected<MCKeyList, std::string> MCReleaseFile::ReadKeyList(std::string_view payload)
{
    return Read("the key list",
                [&]
                {
                    const MCJson json = Object(payload);
                    MCKeyList keys;
                    keys.Format = Format(json);
                    keys.Issue = Count(json, IssueKey);
                    keys.LowestRelease = Count(json, LowestReleaseKey);

                    if (json.contains(EpochKey))
                    {
                        keys.Epoch = Count(json, EpochKey);
                    }

                    const MCJson& list = Array(json, ReleaseKeysKey);

                    if (list.empty() || list.size() > MaxReleaseKeys)
                    {
                        Fail("names {} release keys (1 to {})", list.size(), MaxReleaseKeys);
                    }

                    for (const MCJson& entry : list)
                    {
                        const std::optional<MCSignedFile::MCPublicKey> key =
                            entry.is_string() ? MCSignedFile::KeyFromBase64(entry.get_ref<const std::string&>())
                                              : std::nullopt;

                        if (!key)
                        {
                            Fail("a release key isn't an Ed25519 public key in base64");
                        }

                        keys.ReleaseKeys.push_back(*key);
                    }

                    return keys;
                });
}

std::string MCReleaseFile::KeyListPayload(const MCKeyList& keys)
{
    MCJson list = MCJson::array();

    for (const MCSignedFile::MCPublicKey& key : keys.ReleaseKeys)
    {
        list.push_back(ToBase64(key));
    }

    return MCJson{{FormatKey, keys.Format},
                  {IssueKey, keys.Issue},
                  {ReleaseKeysKey, std::move(list)},
                  {LowestReleaseKey, keys.LowestRelease},
                  {EpochKey, keys.Epoch}}
        .dump(2);
}
