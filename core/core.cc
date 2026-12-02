#include "core/pch.hh"

#include "core/core.hh"

#include "core/cmdline.hh"
#include "core/exception.hh"
#include "core/res/image.hh"
#include "core/threading.hh"
#include "core/utils/physfs.hh"

constexpr static std::string_view DATA_DIRNAME = "data";
constexpr static std::string_view MODS_DIRNAME = "mods";
constexpr static std::string_view MOD_EXTENSION = ".vmod";

static std::filesystem::path s_base_root;
static std::filesystem::path s_data_root;
static std::filesystem::path s_user_root;
static std::filesystem::path s_mods_root;

const std::filesystem::path& core::base_root = s_base_root;
const std::filesystem::path& core::data_root = s_data_root;
const std::filesystem::path& core::user_root = s_user_root;
const std::filesystem::path& core::mods_root = s_mods_root;

static bool has_mod_extension(const std::filesystem::path& path)
{
    auto extension = path.extension().string();

    std::ranges::transform(extension, extension.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });

    return extension == MOD_EXTENSION;
}

static void setup_generic(int argc, char** argv, std::string_view user_subdir)
{
    cmdline::create(argc, argv);

    auto physfs_init_ok = PHYSFS_init(argv[0]);
    vx::throw_if_not_fmt(physfs_init_ok, "failed to initialize physfs: {}", utils::physfs_error());

    auto enet_init_fail = static_cast<bool>(enet_initialize());
    vx::throw_if<vx::runtime_error>(enet_init_fail, "failed to initialize enet");

    if(auto root_arg = cmdline::value("root")) {
        s_base_root = std::filesystem::absolute(root_arg.value());
    }
    else if(auto root_env = std::getenv("VOXELIUS_ROOT")) {
        s_base_root = std::filesystem::absolute(root_env);
    }
    else {
        s_base_root = std::filesystem::current_path();
    }

    if(auto data_arg = cmdline::value("data")) {
        s_data_root = std::filesystem::absolute(data_arg.value());
    }
    else {
        s_data_root = s_base_root / DATA_DIRNAME;
    }

    if(auto user_arg = cmdline::value("user")) {
        s_user_root = std::filesystem::absolute(user_arg.value());
    }
    else if(auto user_env = std::getenv("VOXELIUS_USER")) {
        s_user_root = std::filesystem::absolute(user_env);
    }
    else if(auto windows_appdata = std::getenv("APPDATA")) {
        s_user_root = std::filesystem::path(windows_appdata) / user_subdir;
    }
    else if(auto xdg_data_home = std::getenv("XDG_DATA_HOME")) {
        s_user_root = std::filesystem::path(xdg_data_home) / user_subdir;
    }
    else if(auto unix_home = std::getenv("HOME")) {
        s_user_root = std::filesystem::path(unix_home) / ".local/share" / user_subdir;
    }
    else {
        s_user_root = s_base_root;
    }

    if(auto mods_arg = cmdline::value("mods")) {
        s_mods_root = std::filesystem::absolute(mods_arg.value());
    }
    else {
        s_mods_root = s_user_root / MODS_DIRNAME;
    }

    msg::log_info("base_root set to {}", s_base_root.generic_string());
    msg::log_info("data_root set to {}", s_data_root.generic_string());
    msg::log_info("user_root set to {}", s_user_root.generic_string());
    msg::log_info("mods_root set to {}", s_mods_root.generic_string());

    std::filesystem::create_directories(s_user_root);
    std::filesystem::create_directories(s_mods_root);

    auto mount_data_ok = PHYSFS_mount(reinterpret_cast<const char*>(s_data_root.u8string().c_str()), nullptr, false);
    vx::throw_if_not_fmt(mount_data_ok, "failed to mount {}: {}", s_data_root.generic_string(), utils::physfs_error());

    std::error_code mods_error;
    std::filesystem::directory_iterator mods_it(s_mods_root, mods_error);

    if(mods_error) {
        msg::log_warning("{}: {}", s_mods_root.generic_string(), mods_error.message());
    }
    else {
        std::unordered_set<std::string> mounted;

        for(const auto& entry : mods_it) {
            std::error_code entry_error;
            auto directory = entry.is_directory(entry_error);

            if(!directory && !has_mod_extension(entry.path())) {
                continue;
            }

            auto name = std::string();

            if(directory) {
                if(!std::filesystem::exists(entry.path() / "modinfo.conf")) {
                    continue;
                }

                name = entry.path().filename().string();
            }
            else {
                name = entry.path().stem().string();
            }

            if(name.empty()) {
                continue;
            }

            if(!mounted.emplace(name).second) {
                msg::log_warning("{}: duplicate mod name; ignored", name);
                continue;
            }

            if(PHYSFS_exists(name.c_str())) {
                msg::log_warning("{}: shadows content; ignored", name);
                continue;
            }

            auto mount_ok = PHYSFS_mount(reinterpret_cast<const char*>(entry.path().u8string().c_str()), name.c_str(), true);

            if(!mount_ok) {
                msg::log_warning("{}: {}", entry.path().generic_string(), utils::physfs_error());
            }
        }
    }

    Image::register_resource();

    threading::init();
}

void core::setup_client(int argc, char** argv)
{
    setup_generic(argc, argv, "voxelius-client");
}

void core::setup_server(int argc, char** argv)
{
    setup_generic(argc, argv, "voxelius-server");
}

void core::teardown(void)
{
    threading::shutdown();

    enet_deinitialize();

    auto physfs_deinit_ok = PHYSFS_deinit();
    vx::throw_if_not_fmt(physfs_deinit_ok, "failed to de-initialize physfs: {}", utils::physfs_error());
}
