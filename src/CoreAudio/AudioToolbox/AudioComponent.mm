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

#include <AudioToolbox/AudioComponent.h>
#include <AudioToolbox/AUComponent.h>
#include <CarbonCore/Components.h>
#include <CarbonCore/Resources.h>
#include <CarbonCore/MacErrors.h>
#include <CarbonCore/MacMemory.h>
#include "AudioComponentManager.h"
#include "AudioUnitUtilitiesInternal.h"
#include <iostream>
#include <new>
#include <algorithm>

AudioComponent AudioComponentRegister(const AudioComponentDescription *inDesc, CFStringRef inName,
	UInt32 inVersion, AudioComponentFactoryFunction inFactory)
{
	if (!inDesc || !inName || !inFactory)
		return nullptr;

	try
	{
		std::string name;
		if (!AudioComponentManager::copyUTF8String(inName, name))
			return nullptr;
		return AudioComponentManager::instance()->registerComponent(inDesc, name, inVersion, inFactory);
	}
	catch (const std::bad_alloc&) { return nullptr; }
}

// iOS's I/O unit, RemoteIO, is the HAL output unit here: output on element 0, input on element 1
// once enabled, both on the default devices.
static const AudioComponentDescription* resolveRemoteIO(const AudioComponentDescription* desc,
	AudioComponentDescription* storage)
{
	if (desc && desc->componentType == kAudioUnitType_Output && desc->componentSubType == kAudioUnitSubType_RemoteIO)
	{
		*storage = *desc;
		storage->componentSubType = kAudioUnitSubType_HALOutput;
		return storage;
	}
	return desc;
}

static AudioComponent nextCarbonComponent(AudioComponent previous, const AudioComponentDescription* desc)
{
	Component component = reinterpret_cast<Component>(previous);
	while ((component = ::FindNextComponent(component, const_cast<ComponentDescription*>(
		reinterpret_cast<const ComponentDescription*>(desc)))) != nullptr)
	{
		AudioComponentDescription found;
		if (::GetComponentInfo(component, reinterpret_cast<ComponentDescription*>(&found), nullptr, nullptr, nullptr) != noErr
			|| AudioComponentManager::instance()->findMatching(&found).empty())
			return reinterpret_cast<AudioComponent>(component);
	}
	return nullptr;
}

AudioComponent AudioComponentFindNext(AudioComponent inComponent, const AudioComponentDescription* inDesc)
{
	if (!inDesc)
		return nullptr;
	AudioComponentDescription storage;
	const AudioComponentDescription* desc = resolveRemoteIO(inDesc, &storage);
	auto matching = AudioComponentManager::instance()->findMatching(desc);
	if (!inComponent && !matching.empty())
		return matching.front();
	if (AudioComponentManager::isOurInstance(inComponent))
	{
		auto it = std::find(matching.begin(), matching.end(), inComponent);
		if (it == matching.end())
			return nullptr;
		if (++it != matching.end())
			return *it;
		// Managed integer IDs are not Carbon handles. Begin the legacy list
		// only after exhausting the managed list, omitting duplicate types.
		return nextCarbonComponent(nullptr, desc);
	}
	return nextCarbonComponent(inComponent, desc);
}

UInt32 AudioComponentCount(const AudioComponentDescription* inDesc)
{
	if (!inDesc)
		return 0;
	AudioComponentDescription storage;
	const AudioComponentDescription* desc = resolveRemoteIO(inDesc, &storage);
	UInt32 count = static_cast<UInt32>(AudioComponentManager::instance()->findMatching(desc).size());
	AudioComponent component = nullptr;
	while ((component = nextCarbonComponent(component, desc)) != nullptr)
		++count;
	return count;
}

OSStatus AudioComponentCopyName(AudioComponent component, CFStringRef* outName) try
{
	if (!outName)
		return paramErr;
	*outName = nullptr;
	if (!component)
		return invalidComponentID;
	if (AudioComponentManager::isOurInstance(component))
	{
		std::string name;
		OSStatus status = AudioComponentManager::instance()->getName(component, &name);

		if (status == noErr)
			*outName = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(name.data()),
				static_cast<CFIndex>(name.size()), kCFStringEncodingUTF8, false);
		else
			*outName = nullptr;

		return status == noErr && !*outName ? memFullErr : status;
	}
	else
	{
		Handle handle = ::NewEmptyHandle();
		if (!handle)
			return memFullErr;
		OSStatus status = ::GetComponentInfo(Component(component), nullptr, handle, nullptr, nullptr);

		if (status != noErr)
		{
			::DisposeHandle(handle);
			*outName = nullptr;
			return status;
		}
		else
		{
			*outName = ::CFStringCreateWithPascalString(nullptr, ConstStr255Param(*handle), kCFStringEncodingMacRoman);
			::DisposeHandle(handle);
			return noErr;
		}
	}
}

catch (const std::bad_alloc&)
{
	if (outName) *outName = nullptr;
	return memFullErr;
}

OSStatus AudioComponentGetDescription(AudioComponent component, AudioComponentDescription* outDesc)
{
	if (!outDesc) return paramErr;
	if (!component) return invalidComponentID;
	if (AudioComponentManager::isOurInstance(component))
	{
		return AudioComponentManager::instance()->getDescription(component, outDesc);
	}
	else
	{
		return ::GetComponentInfo(Component(component), (ComponentDescription*) outDesc, nullptr, nullptr, nullptr);
	}
}

#pragma pack(push, 1)
struct PlatformInfo
{
	uint32_t ComponentFlags;
	uint32_t CodeType;
	uint16_t CodeId;
	uint16_t PlatformType;
};

struct CarbonThng
{
    uint32_t Type;
    uint32_t Subtype;
    uint32_t Manufacturer;
    uint32_t ComponentFlags;
    uint32_t ComponentFlagsMask;
    uint32_t CodeType;
    uint16_t CodeId;
    uint32_t NameType;
    uint16_t NameId;
    uint32_t InfoType;
    uint16_t InfoId;
    uint32_t IconType;
    uint16_t IconId;
    uint32_t ComponentVersion;
    uint32_t RegistrationFlags;
    uint16_t IconFamilyId;

    uint32_t PlatformInfoCount;
    PlatformInfo PlatformInfos[];
};
#pragma pack(pop)
#ifdef __LITTLE_ENDIAN__
#	define SWAP(x) x = _bswap(x)

static inline uint32_t _bswap(uint32_t v) { return __builtin_bswap32(v); }

#else
#	define SWAP(x)
#endif

OSStatus AudioComponentGetVersion(AudioComponent component, UInt32* outVersion)
{
	if (!outVersion) return paramErr;
	if (!component) return invalidComponentID;
	if (AudioComponentManager::isOurInstance(component))
	{
		return AudioComponentManager::instance()->getVersion(component, (uint32_t*) outVersion);
	}
	else
	{
		ResFileRefNum resFile, oldFile;
		AudioComponentDescription desc;
		OSStatus status;
		
		status = ::AudioComponentGetDescription(component, &desc);
		if (status != noErr)
			return status;

		status = ::OpenAComponentResFile(Component(component), &resFile);
		if (status != noErr)
			return status;

		oldFile = ::CurResFile();
		::UseResFile(resFile);

		const ResourceCount count = ::Count1Resources('thng');
		bool found = false;

		for (int i = 1; i <= count; i++)
		{
			Handle handle = ::Get1IndResource('thng', i);
			if (handle && ::GetHandleSize(handle) >= static_cast<Size>(sizeof(CarbonThng)))
			{
				CarbonThng thng = *((CarbonThng*) *handle);

				SWAP(thng.Type);
				SWAP(thng.Subtype);
				SWAP(thng.Manufacturer);

				if (thng.Type == desc.componentType && thng.Subtype == desc.componentSubType && thng.Manufacturer == desc.componentManufacturer)
				{
					SWAP(thng.ComponentVersion);
					*outVersion = thng.ComponentVersion;
					found = true;
					break;
				}
			}
		}

		::UseResFile(oldFile);
		::CloseComponentResFile(resFile);

		return found ? noErr : invalidComponentID;
	}
}

#if !TARGET_OS_IPHONE

NSImage* AudioComponentGetIcon(AudioComponent)
{
	return nullptr;
}

#else

UIImage* AudioComponentGetIcon(AudioComponent, float)
{
	return nullptr;
}

#endif

OSStatus AudioComponentInstanceNew(AudioComponent component, AudioComponentInstance* outInstance)
{
	if (!outInstance) return paramErr;
	*outInstance = nullptr;
	if (!component) return invalidComponentID;
	if (AudioComponentManager::isOurInstance(component))
	{
		return AudioComponentManager::instance()->instantiate(component, outInstance);
	}
	else
	{
		return ::OpenAComponent(Component(component), (ComponentInstance*) outInstance);
	}
}

void AudioComponentInstantiate(AudioComponent, AudioComponentInstantiationOptions, void(^)(AudioComponentInstance, OSStatus))
{
	std::cerr << "AudioComponentInstantiate(): NOT IMPLEMENTED\n";
}

OSStatus AudioComponentInstanceDispose(AudioComponentInstance inst)
{
	if (!inst)
		return badComponentInstance;
	if (AudioComponentManager::isOurInstance(inst))
	{
		return AudioComponentManager::instance()->dispose(inst);
	}
	else
	{
		AUListenersForgetUnit(inst);
		return ::CloseComponent(inst);
	}
}

AudioComponent AudioComponentInstanceGetComponent(AudioComponentInstance inst)
{
	if (!inst)
		return nullptr;
	if (AudioComponentManager::isOurInstance(inst))
	{
		return AudioComponentManager::instance()->getComponent(inst);
	}
	else
	{
		return (AudioComponent) ::GetComponentIDFromComponentInstance(inst);
	}
}

Boolean AudioComponentInstanceCanDo(AudioComponentInstance inst, SInt16 sel)
{
	if (!inst)
		return false;
	if (AudioComponentManager::isOurInstance(inst))
	{
		AudioComponentPlugInInterface* iface = AudioComponentManager::instance()->instanceInterface(inst);
		return iface && iface->Lookup && iface->Lookup(sel) != nullptr;
	}
	else
	{
		return ::CallComponentCanDo(inst, sel);
	}
}

OSStatus AudioComponentCopyConfigurationInfo(AudioComponent, CFDictionaryRef* outInfo)
{
	if (!outInfo)
		return paramErr;
	*outInfo = nullptr;
	return unimpErr;
}

OSStatus AudioComponentValidate(AudioComponent, CFDictionaryRef, AudioComponentValidationResult* result)
{
	if (!result)
		return paramErr;
	*result = kAudioComponentValidationResult_Unknown;
	return unimpErr;
}
