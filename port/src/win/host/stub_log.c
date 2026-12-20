/* Log of the port: creator-stubs.log in the current folder (see include/log.hpp). */
#include <format>
#include <fstream>
#include <iostream>
#include <mutex>
#include <set>
#include <string>
#include <string_view>

#include "log.hpp"
#include "stubs.h"

namespace {

class Log {
public:
    void line(std::string_view text)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        write("     " + std::string(text) + "\n");
    }

    void first_call(std::string_view name)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (!seen_.insert(std::string(name)).second) {
            return;
        }
        write(std::format("{:4} first call: {}\n", seen_.size(), name));
    }

    [[nodiscard]] int count() const { return static_cast<int>(seen_.size()); }

private:
    void write(const std::string &text)
    {
        std::ostream &out = open();
        out << text;
        out.flush();                              /* a crash must not lose the lines before it */
    }

    /* the log file, opened at the first line; without it the lines go to the error output */
    std::ostream &open()
    {
        if (!tried_) {
            tried_ = true;
            file_.open("creator-stubs.log");
            if (file_.is_open()) {
                file_ << std::format("Creator placeholder log; data folder: {}\n", stub_data_folder());
            }
        }
        if (file_.is_open()) {
            return file_;
        }
        return std::cerr;
    }

    std::mutex mutex_;
    std::ofstream file_;
    bool tried_ = false;
    std::set<std::string, std::less<>> seen_;
};

Log &the_log()
{
    static Log log;                               /* one log per run, created on first use */
    return log;
}

}  // namespace

void log_line(std::string_view text) { the_log().line(text); }

void stub_once(std::string_view name) { the_log().first_call(name); }

void stub_first_call(const char *name) { the_log().first_call(name); }

int stub_count() { return the_log().count(); }

const char *stub_data_folder()
{
    const char *folder = setting("data");         /* CREATOR_DATA or creator.ini */
    return folder != nullptr && *folder != 0 ? folder : ".";
}
