#pragma once
#include <iostream>
#include <utility>
struct AuditLog {
    template <typename T> AuditLog& operator<<(T&& value) {
        if constexpr (requires { std::cerr << std::forward<T>(value); }) std::cerr << std::forward<T>(value);
        return *this;
    }
    ~AuditLog() { std::cerr << '\n'; }
};
#define LogError AuditLog()
#define LogWarn AuditLog()
#define LogInfo AuditLog()
#define LogDebug AuditLog()
#define VAR(x) " " #x "=" << (x)
#define VAR_VOIDP(x) " " #x "=" << static_cast<void*>(x)
#define LogFunc ((void)0)
