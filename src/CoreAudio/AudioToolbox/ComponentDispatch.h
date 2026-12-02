/*
This file is part of Darling.

Copyright (C) 2020 Lubos Dolezel

Darling is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Darling is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Darling.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef _COMPONENT_DISPATCH_H
#define _COMPONENT_DISPATCH_H
#include "AudioComponentManager.h"
#include <CarbonCore/Components.h>
#include <cstring>
#include <type_traits>

template <typename First, typename... Rest>
void assignParams(ComponentParameters* cp, size_t totalArgs, size_t argumentIndex, First arg, Rest... rest)
{
#if __LP64__
    long& parameter = cp->params[argumentIndex];
#else
    long& parameter = cp->params[totalArgs - argumentIndex - 1];
#endif
    if constexpr (std::is_floating_point<First>::value)
    {
        static_assert(sizeof(First) <= sizeof(parameter),
            "Floating-point component argument exceeds one parameter slot");
        // ComponentParameters contains the caller's argument data in long-sized
        // slots. Preserve the floating-point representation, not its integer
        // conversion; zero any unused slot bytes without type-punning.
        // https://developer.apple.com/documentation/coreservices/componentparameters/1516563-params
        // https://developer.apple.com/library/archive/documentation/Carbon/Conceptual/Carbon64BitGuide/OtherAPIChanges/OtherAPIChanges.html
        parameter = 0;
        std::memcpy(&parameter, &arg, sizeof(arg));
    }
    else
        parameter = long(arg);

    if constexpr (sizeof...(Rest) > 0)
        assignParams(cp, totalArgs, argumentIndex+1, rest...);
}

template <typename ...Args>
OSStatus dispatchCall(AudioComponentInstance inUnit, SInt16 sel, Args... args)
{
    if (!inUnit)
        return badComponentInstance;
    if (AudioComponentManager::isOurInstance(inUnit))
    {
        AudioComponentPlugInInterface* iface = AudioComponentManager::instance()->instanceInterface(inUnit);
        if (!iface)
            return badComponentInstance;
        if (!iface->Lookup)
            return badComponentSelector;
        AudioComponentMethod method = iface->Lookup(sel);
        if (method != nullptr)
            {
            // The lookup type is variadic. Calling it directly promotes Float32
            // parameters to double, while audio-unit entry points expect float.
            using Method = OSStatus (*)(void*, Args...);
            return reinterpret_cast<Method>(method)(iface, args...);
            }
        else
            return badComponentSelector;
    }
    else
    {
        ComponentParameters* cp = (ComponentParameters*) alloca(sizeof(ComponentParameters) + sizeof...(Args) * sizeof(long));
        constexpr size_t totalArgs = sizeof...(Args)+1;

        assignParams(cp, totalArgs, 0, inUnit);

        if constexpr (totalArgs > 1)
            assignParams(cp, totalArgs, 1, args...);

        cp->paramSize = totalArgs * sizeof(long);
        cp->what = sel;
        cp->flags = 0;

        return CallComponentDispatch(cp);
    }
}

#endif

