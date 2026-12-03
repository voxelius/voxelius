#ifndef C2D36F48_363A_4627_8F39_6C1F5C906FBB
#define C2D36F48_363A_4627_8F39_6C1F5C906FBB

#include "shared/net/ed25519.hh"

namespace identity
{
extern const bool& is_provided;
extern const ed25519::pair_type& pair;
extern const std::filesystem::path& path;
extern const std::uint64_t& value;
} // namespace identity

namespace identity
{
void init(void);
} // namespace identity

namespace identity
{
void import_file(const std::filesystem::path& path, std::error_code& error);
void export_file(const std::filesystem::path& path, std::error_code& error);
} // namespace identity

#endif /* C2D36F48_363A_4627_8F39_6C1F5C906FBB */
