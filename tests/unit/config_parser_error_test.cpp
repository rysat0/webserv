#include "TestDirectory.hpp"
#include "config/ConfigParser.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

struct ErrorCase
{
    std::string config;
    std::string expected;
};

static std::string server(const std::string& directives)
{
    return "server { " + directives + " location / { root .; } }";
}

static std::string location(const std::string& directives)
{
    return "server { location / { " + directives + " } }";
}

static bool checkError(TestDirectory& dir, const ErrorCase& test)
{
    const std::string path = dir.write("invalid.conf", test.config);
    ConfigParser parser;
    try
    {
        parser.parse(path);
        std::cerr << "Unexpected success: " << test.config << std::endl;
    }
    catch (const std::runtime_error& error)
    {
        if (std::string(error.what()).find(test.expected) != std::string::npos)
            return true;
        std::cerr << test.config << "\nExpected: " << test.expected
                  << "\nActual: " << error.what() << std::endl;
    }
    return false;
}

int main()
{
    TestDirectory dir;
    const std::string local = "listen 127.0.0.1:8080;";
    const std::string wildcard = "listen 0.0.0.0:8080;";
    const ErrorCase tests[] = {
        // Syntax and server structure
        {"", "at least one server"},
        {"# comment only\n", "at least one server"},
        {std::string(1, '\0'), "NUL byte"},
        {"server {}", "at least one location"},
        {"server { location / { root . } }", "Missing ';'"},
        {server("unknown on;"), "Unknown server directive"},
        {location("unknown on;"), "Unknown directive"},
        {"server { location / { root .; } location / { root .; } }", "Duplicate location"},

        {server("listen \"127.0.0.1:80\";"), "Unsupported character"},
        {location("root $dir;"), "Unsupported character"},
        {"server { location / { root .; }", "Expected '}'"},
        {location("location /nested { root .; }"), "Unknown directive"},

        // Listen endpoints and conflicts
        {server("listen 8080;"), "Invalid listen format"},
        {server("listen 127.0.0.1:0;"), "Numeric value too small"},
        {server("listen 127.0.0.1:65536;"), "Numeric value too large"},
        {server("listen 256.0.0.1:80;"), "Numeric value too large"},
        {server("listen 127.0.1:80;"), "Invalid IPv4 address"},
        {server(local + local), "Duplicate directive"},
        {server(local) + server(local), "Conflicting listen addresses"},
        {server(wildcard) + server(local), "Conflicting listen addresses"},
        {server(local) + server(wildcard), "Conflicting listen addresses"},

        {server(local) + server("listen 127.000.0.1:08080;"), "Conflicting listen addresses"},
        {server("listen 127..0.1:80;"), "Empty numeric value"},
        {server("listen 127.0.0.1:80:81;"), "Invalid numeric value"},

        // Body limit and error pages
        {server("client_max_body_size 0;"), "Numeric value too small"},
        {server("client_max_body_size -1;"), "Invalid numeric value"},
        {server("client_max_body_size 1M;"), "Invalid numeric value"},
        {server("client_max_body_size " + std::string(100, '9') + ";"), "Numeric value too large"},
        {server("error_page 600 page;"), "Numeric value too large"},
        {server("error_page 404 a; error_page 404 b;"), "Duplicate error_page"},
        {server("error_page 404 500 page;"), "Invalid argument count"},
        {server("error_page 99 page;"), "Invalid error_page status code"},

        // Locations and paths
        {"server { location relative { root .; } }", "Invalid location prefix"},
        {"server { location /a//b { root .; } }", "Duplicate slash"},
        {"server { location /a/../b { root .; } }", "Invalid path component"},
        {location("root .; alias ./;"), "root and alias cannot coexist"},
        {location("alias ./; root .;"), "root and alias cannot coexist"},
        {location("alias .;"), "Alias requires trailing slash"},
        {location("root missing-dir;"), "Cannot access directory"},
        {location("root invalid.conf;"), "Not a directory"},
        {location("root .; root .;"), "Duplicate directive"},
        {location("index a/b;"), "Invalid index filename"},
        {location("index a b;"), "Invalid argument count"},
        {location("autoindex ON;"), "Invalid autoindex value"},

        // Methods, uploads and CGI
        {location("allow_methods get;"), "Invalid method"},
        {location("allow_methods GET GET;"), "Duplicate method"},
        {location("allow_methods POST;"), "POST requires upload or CGI"},
        {location("root .; upload_store missing-dir;"), "Cannot access directory"},
        {location("cgi_extension py /usr/bin/python3;"), "Invalid CGI setting"},
        {location("cgi_extension .py python3;"), "Invalid CGI setting"},
        {location("upload_store .; cgi_extension .py /usr/bin/python3;"), "Upload and CGI"},
        {location("allow_methods DELETE; cgi_extension .py /usr/bin/python3;"), "DELETE cannot"},

        {location("cgi_extension . /usr/bin/python3;"), "Invalid CGI setting"},
        {location("cgi_extension off /usr/bin/python3;"), "Invalid CGI setting"},
        {location("root .; cgi_extension .py /tmp;"), "Not a regular file"},

        // Redirects
        {location("return 302 https://example.com/%;"), "Invalid percent encoding"},
        {location("return 302 https://example.com/%2;"), "Invalid percent encoding"},
        {location("return 301 https://example.com/; autoindex off;"), "Invalid directive in redirect"},
        {location("upload_store off; return 301 https://example.com/;"), "Invalid directive in redirect"},
        {location("return 301 https://example.com/; cgi_extension off;"), "Invalid directive in redirect"},
        {location("return 303 http://example.com/;"), "Numeric value too large"},
        {location("return 302 /relative;"), "Invalid redirect scheme"},
        {location("return 302 http:///path;"), "Missing redirect host"},
        {location("return 301 https://example.com/%xx;"), "Invalid percent encoding"},
        {location("root .; return 302 https://example.com/;"), "Invalid directive in redirect"}
    };

    const std::size_t count = sizeof(tests) / sizeof(tests[0]);
    std::size_t i = 0;
    std::size_t failures = 0;
    while (i < count)
    {
        if (checkError(dir, tests[i]) == false)
            ++failures;
        ++i;
    }
    std::cout << count - failures << "/" << count << " passed" << std::endl;
    if (failures != 0)
        return 1;
    return 0;
}
