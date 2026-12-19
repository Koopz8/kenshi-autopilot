// Money.h - the player faction's cats.
#pragma once
namespace Money
{
    int  Get();
    bool Take(int amount);   // false (and nothing taken) if short
    void Add(int amount);
    const char* Fmt(int amount);   // "1,240c" (static buffer)
}
