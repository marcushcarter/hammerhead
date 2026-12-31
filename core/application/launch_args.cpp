#include <core/application/launch_args.h>

namespace hh {

LaunchArgs& launch_args()
{
    static LaunchArgs instance;
    return instance;
}

void LaunchArgs::parse(const std::vector<std::filesystem::path>& p_args)
{
    for (size_t i = 1; i < p_args.size(); i++) {
        const std::filesystem::path& a = p_args[i];
        if (a == "--game") game = true;
        else if (a == "--pie") pie = true;
        else if (a == "--debug") debug = true;
        else if (a == "--project" && i + 1 < p_args.size()) project = p_args[++i];
        else if (a == "--world" && i + 1 < p_args.size()) world = p_args[++i];
    }
}

}
