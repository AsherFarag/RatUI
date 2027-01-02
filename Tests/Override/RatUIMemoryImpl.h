#pragma once
// Replaces Shared with a type that is not std::shared_ptr, so the suite catches RatUI code that assumes it is.
#include <memory>

namespace RatUITest
{
    template<typename T>
    struct TestShared
    {
        std::shared_ptr<T> Ptr;

        T* operator->() const { return Ptr.get(); }
        T& operator*() const { return *Ptr; }
        explicit operator bool() const { return static_cast<bool>( Ptr ); }
    };
}

#define RATUI_SHARED_PTR_IMPL RatUITest::TestShared

namespace RatUI
{
    template<typename T, typename... Args>
    RatUITest::TestShared<T> MakeShared( Args&&... a_Args )
    {
        return { std::make_shared<T>( std::forward<Args>( a_Args )... ) };
    }
}
