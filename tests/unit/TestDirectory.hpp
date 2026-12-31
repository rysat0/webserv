#ifndef TEST_DIRECTORY_HPP
#define TEST_DIRECTORY_HPP

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <unistd.h>

// Test-only workspace for configs and files created by the tests.
class TestDirectory
{
    public:
        TestDirectory()
        {
            char pattern[] = "/tmp/webserv-unit-XXXXXX";
            if (::mkdtemp(pattern) == NULL)
                throw std::runtime_error("Cannot create test directory");
            this->path_ = pattern;
        }

        ~TestDirectory()
        {
            while (!this->files_.empty())
            {
                std::remove(this->files_.back().c_str());
                this->files_.pop_back();
            }
            ::rmdir(this->path_.c_str());
        }

        std::string write(const std::string& name, const std::string& data)
        {
            if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos)
                throw std::runtime_error("Expected a test filename");

            const std::string path = this->path_ + "/" + name;
            this->files_.push_back(path);
            std::ofstream file(path.c_str(), std::ios::binary);
            file << data;
            file.close();
            if (file.fail())
                throw std::runtime_error("Cannot write " + path);
            return path;
        }

    private:
        TestDirectory(const TestDirectory&);
        TestDirectory& operator=(const TestDirectory&);

        std::string path_;
        std::vector<std::string> files_;
};

#endif
