#ifndef B779E645_7AC1_4250_8292_7CEC13620351
#define B779E645_7AC1_4250_8292_7CEC13620351

namespace core
{
extern const std::filesystem::path& base_root;
extern const std::filesystem::path& data_root;
extern const std::filesystem::path& user_root;
extern const std::filesystem::path& mods_root;
} // namespace core

namespace core
{
void setup_client(int argc, char** argv);
void setup_server(int argc, char** argv);
void teardown(void);
} // namespace core

#endif /* B779E645_7AC1_4250_8292_7CEC13620351 */
