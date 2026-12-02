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
#include "AudioComponentManager.h"
#include <algorithm>
#include <cstdlib>
#include <new>
#include <limits>
#include "AudioUnitUtilitiesInternal.h"
#include <CoreFoundation/CoreFoundation.h>
#include <CarbonCore/MacErrors.h>

AudioComponentManager::AudioComponentManager()
{
	discoverComponents();
}

void AudioComponentManager::discoverComponents()
{
	discoverComponents("/System/Library/Components");
	discoverComponents("/Library/Components");
	discoverComponents("/Library/Audio/Plug-Ins/Components");

	const char* home = ::getenv("HOME");
	if (home != NULL)
	{
		std::string userPath = home;
		userPath += "/Library/Audio/Plug-Ins/Components";

		discoverComponents(userPath.c_str());
	}
}

void AudioComponentManager::discoverComponents(const char* dir)
{
	CFStringRef strDir = CFStringCreateWithCString(nullptr, dir, kCFStringEncodingUTF8);
	if (!strDir)
		return;
	CFURLRef urlDir = CFURLCreateWithFileSystemPath(nullptr, strDir, kCFURLPOSIXPathStyle, true);
	CFRelease(strDir);
	if (!urlDir)
		return;

	for (CFStringRef extension : {CFSTR("component"), CFSTR("audiocomp")})
	{
		CFArrayRef bundles = CFBundleCreateBundlesFromDirectory(nullptr, urlDir, extension);
		if (!bundles)
			continue;
		for (CFIndex i = 0; i < CFArrayGetCount(bundles); ++i)
			analyzeComponent(static_cast<CFBundleRef>(const_cast<void*>(CFArrayGetValueAtIndex(bundles, i))));
		// Elements obtained through GetValueAtIndex are borrowed from the array.
		CFRelease(bundles);
	}
	CFRelease(urlDir);
}

bool AudioComponentManager::copyUTF8String(CFStringRef string, std::string& out)
{
	if (!string || CFGetTypeID(string) != CFStringGetTypeID())
		return false;
	const CFIndex length = CFStringGetLength(string);
	CFIndex bytes = 0;
	if (CFStringGetBytes(string, CFRangeMake(0, length), kCFStringEncodingUTF8, 0, false,
		nullptr, 0, &bytes) != length || bytes < 0)
		return false;
	std::string converted(static_cast<size_t>(bytes), '\0');
	CFIndex used = 0;
	if (bytes && (CFStringGetBytes(string, CFRangeMake(0, length), kCFStringEncodingUTF8, 0, false,
		reinterpret_cast<UInt8*>(&converted[0]), bytes, &used) != length || used != bytes))
		return false;
	out.swap(converted);
	return true;
}

static bool isString(CFStringRef str)
{
	if (!str)
		return false;
	if (CFGetTypeID(str) != CFStringGetTypeID())
		return false;
	return true;
}

static UInt32 stringToFourCC(CFStringRef str)
{
	std::string value;
	if (!AudioComponentManager::copyUTF8String(str, value) || value.size() != 4)
		return 0;
	return (UInt32(static_cast<unsigned char>(value[0])) << 24)
		| (UInt32(static_cast<unsigned char>(value[1])) << 16)
		| (UInt32(static_cast<unsigned char>(value[2])) << 8)
		| UInt32(static_cast<unsigned char>(value[3]));
}

void AudioComponentManager::analyzeComponent(CFBundleRef bundle)
{
	CFDictionaryRef dict = CFBundleGetInfoDictionary(bundle);
	if (!dict)
		return;
	CFArrayRef components = (CFArrayRef) CFDictionaryGetValue(dict, CFSTR("AudioComponents"));

	if (!components || CFGetTypeID(components) != CFArrayGetTypeID())
		return;

	for (CFIndex i = 0; i < CFArrayGetCount(components); i++)
	{
		CFDictionaryRef props = (CFDictionaryRef) CFArrayGetValueAtIndex(components, i);
		if (!props || CFGetTypeID(props) != CFDictionaryGetTypeID())
			continue;

		CFStringRef name, manufacturer, type, subtype, factoryFunction;
		CFNumberRef version;
		CFBooleanRef sandboxSafe;

		name = (CFStringRef) CFDictionaryGetValue(props, CFSTR("name"));
		manufacturer = (CFStringRef) CFDictionaryGetValue(props, CFSTR("manufacturer"));
		type = (CFStringRef) CFDictionaryGetValue(props, CFSTR("type"));
		subtype = (CFStringRef) CFDictionaryGetValue(props, CFSTR("subtype"));
		factoryFunction = (CFStringRef) CFDictionaryGetValue(props, CFSTR("factoryFunction"));

		if (!isString(name) || !isString(manufacturer) || !isString(type) || !isString(subtype) || !isString(factoryFunction))
			continue;

		version = (CFNumberRef) CFDictionaryGetValue(props, CFSTR("version"));
		sandboxSafe = (CFBooleanRef) CFDictionaryGetValue(props, CFSTR("sandboxSafe"));

		if (version && CFGetTypeID(version) != CFNumberGetTypeID())
			version = nullptr;

		if (!sandboxSafe)
			sandboxSafe = kCFBooleanFalse;

		CFURLRef bundleUrl = CFBundleCopyBundleURL(bundle);
		if (!bundleUrl)
			continue;
		CFStringRef bundlePath = CFURLCopyFileSystemPath(bundleUrl, kCFURLPOSIXPathStyle);
		CFRelease(bundleUrl);
		if (!bundlePath)
			continue;

		AudioComponentDescription desc;
		desc.componentType = stringToFourCC(type);
		desc.componentSubType = stringToFourCC(subtype);
		desc.componentManufacturer = stringToFourCC(manufacturer);
		desc.componentFlags = 0;
		desc.componentFlagsMask = 0;

		AudioComponentFlags flags = 0;
		if (sandboxSafe == kCFBooleanTrue)
			flags |= kAudioComponentFlag_SandboxSafe;

		UInt32 versionValue = 0;
		if (version)
			CFNumberGetValue(version, kCFNumberSInt32Type, &versionValue);

		std::string nameUTF8, pathUTF8, factoryUTF8;
		if (desc.componentType && desc.componentSubType && desc.componentManufacturer
			&& copyUTF8String(name, nameUTF8) && copyUTF8String(bundlePath, pathUTF8)
			&& copyUTF8String(factoryFunction, factoryUTF8)
			&& !pathUTF8.empty() && !factoryUTF8.empty()
			&& pathUTF8.find('\0') == std::string::npos && factoryUTF8.find('\0') == std::string::npos)
			registerComponent(&desc, nameUTF8, versionValue, pathUTF8.c_str(), factoryUTF8.c_str(), flags);
		CFRelease(bundlePath);
	}
}

AudioComponentManager* AudioComponentManager::instance()
{
	static AudioComponentManager inst;
	return &inst;
}

bool AudioComponentManager::isOurInstance(AudioComponentInstance instance)
{
	uint32_t v = uint32_t(uintptr_t(instance));
	return v & 0x80000000;
}

bool AudioComponentManager::isOurInstance(AudioComponent component)
{
	return isOurInstance(AudioComponentInstance(component));
}


static bool sameComponent(const AudioComponentDescription& a, const AudioComponentDescription& b)
{
	return a.componentType == b.componentType
		&& a.componentSubType == b.componentSubType
		&& a.componentManufacturer == b.componentManufacturer;
}

// Puts the matches in registration order, except that several versions of
// the same component (identical type, subtype and manufacturer) come newest
// first, as the Component Manager's version rule (componentDoAutoVersion)
// describes. The versions take the places their component's entries had, so
// other components keep their positions.
void AudioComponentManager::orderMatches(std::vector<const RegisteredComponent*>& matches)
{
	// Component IDs are handed out in increasing order.
	std::sort(matches.begin(), matches.end(), [](const RegisteredComponent* a, const RegisteredComponent* b) {
		return uintptr_t(a->id) < uintptr_t(b->id);
	});

	std::vector<bool> placed(matches.size(), false);

	for (size_t i = 0; i < matches.size(); i++)
	{
		if (placed[i])
			continue;

		std::vector<size_t> slots;
		for (size_t j = i; j < matches.size(); j++)
		{
			if (!placed[j] && sameComponent(matches[i]->desc, matches[j]->desc))
				slots.push_back(j);
		}

		std::vector<const RegisteredComponent*> versions;
		for (size_t slot : slots)
		{
			versions.push_back(matches[slot]);
			placed[slot] = true;
		}

		// Equal versions keep their registration order.
		std::stable_sort(versions.begin(), versions.end(), [](const RegisteredComponent* a, const RegisteredComponent* b) {
			return a->version > b->version;
		});

		for (size_t k = 0; k < slots.size(); k++)
			matches[slots[k]] = versions[k];
	}
}

std::vector<AudioComponent> AudioComponentManager::findMatching(const AudioComponentDescription* cd)
{
	std::vector<const RegisteredComponent*> matches;
	if (!cd)
		return {};
	std::lock_guard<std::mutex> lock(m_mutex);

	for (auto const& [componentId, d] : m_components)
	{
		if (!cd->componentManufacturer || cd->componentManufacturer == d.desc.componentManufacturer)
		{
			if (!cd->componentSubType || cd->componentSubType == d.desc.componentSubType)
			{
				if (!cd->componentType || cd->componentType == d.desc.componentType)
				{
					if (d.flags & kAudioComponentFlag_Unsearchable)
					{
						if (!cd->componentManufacturer || !cd->componentSubType || !cd->componentType)
							continue;
					}
					matches.push_back(&d);
				}
			}
		}
	}

	orderMatches(matches);

	std::vector<AudioComponent> rv;
	rv.reserve(matches.size());
	for (const RegisteredComponent* d : matches)
		rv.push_back(d->id);
	return rv;
}

AudioComponent AudioComponentManager::registerComponent(const AudioComponentDescription* desc, const std::string& name,
		uint32_t version, AudioComponentFactoryFunction factory)
{
	std::lock_guard<std::mutex> lock(m_mutex);

	if (!desc || m_nextComponentId == std::numeric_limits<uint32_t>::max())
		return nullptr;
	RegisteredComponent rc;
	rc.desc = *desc;
	rc.name = name;
	rc.version = version;
	rc.factory = factory;
	rc.id = (AudioComponent) uintptr_t(m_nextComponentId++);

	m_components.insert({ rc.id, rc });

	return rc.id;
}

AudioComponent AudioComponentManager::registerComponent(const AudioComponentDescription* desc, const std::string& name,
		uint32_t version, const char* bundlePath, const char* entryPointName, AudioComponentFlags flags)
{
	std::lock_guard<std::mutex> lock(m_mutex);

	if (!desc || m_nextComponentId == std::numeric_limits<uint32_t>::max())
		return nullptr;
	RegisteredComponent rc;
	rc.desc = *desc;
	rc.name = name;
	rc.version = version;
	rc.factory = nullptr;
	rc.bundlePath = bundlePath;
	rc.entryPointName = entryPointName;
	rc.id = (AudioComponent) uintptr_t(m_nextComponentId++);
	rc.flags = flags;

	m_components.insert({ rc.id, rc });

	return rc.id;
}

CFBundleRef AudioComponentManager::bundleFromPath(const char* path)
{
	CFStringRef cfpath = CFStringCreateWithCString(nullptr, path, kCFStringEncodingUTF8);

	if (!cfpath)
		return nullptr;
	CFURLRef url = CFURLCreateWithFileSystemPath(nullptr, cfpath, kCFURLPOSIXPathStyle, true);
	CFRelease(cfpath);

	if (!url)
		return nullptr;
	CFBundleRef bundle = CFBundleCreate(nullptr, url);
	CFRelease(url);

	return bundle;
}

AudioComponentManager::LoadedFactory::~LoadedFactory()
{
	if (bundle)
		CFRelease(bundle);
}

OSStatus AudioComponentManager::instantiate(AudioComponent c, AudioComponentInstance* out) try
{
	if (!out)
		return paramErr;
	*out = nullptr;
	AudioComponentDescription description;
	AudioComponentFactoryFunction factory;
	std::string bundlePath, entryPointName;
	std::shared_ptr<LoadedFactory> loaded;
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		auto it = m_components.find(c);
		if (it == m_components.end())
			return invalidComponentID;
		description = it->second.desc;
		factory = it->second.factory;
		bundlePath = it->second.bundlePath;
		entryPointName = it->second.entryPointName;
		loaded = it->second.loadedFactory.lock();
	}

	if (!factory)
	{
		if (!loaded)
		{
			// Loading may execute plugin initializers. No registry lock is held.
			auto candidate = std::make_shared<LoadedFactory>();
			candidate->bundle = bundleFromPath(bundlePath.c_str());
			if (!candidate->bundle)
				return invalidComponentID;
			CFStringRef factoryName = CFStringCreateWithCString(nullptr, entryPointName.c_str(), kCFStringEncodingUTF8);
			if (!factoryName)
				return memFullErr;
			candidate->factory = reinterpret_cast<AudioComponentFactoryFunction>(
				CFBundleGetFunctionPointerForName(candidate->bundle, factoryName));
			CFRelease(factoryName);
			if (!candidate->factory)
				return invalidComponentID;
			{
				std::lock_guard<std::mutex> lock(m_mutex);
				auto& registration = m_components.at(c);
				loaded = registration.loadedFactory.lock();
				if (!loaded)
				{
					loaded = candidate;
					registration.loadedFactory = loaded;
				}
			}
			// A duplicate candidate's bundle is released outside the lock.
		}
		factory = loaded->factory;
	}

	// Reserve all manager bookkeeping before factory/Open. A failed Open may
	// free its own interface, and Close is valid only after successful Open.
	AudioComponentInstance handle = nullptr;
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (m_nextComponentInstanceId == std::numeric_limits<uint32_t>::max())
			return memFullErr;
		handle = reinterpret_cast<AudioComponentInstance>(uintptr_t(m_nextComponentInstanceId++));
		m_componentInstances.emplace(handle, ComponentInstanceData{c, nullptr, loaded, true});
	}
	auto rollback = [&] {
		std::lock_guard<std::mutex> lock(m_mutex);
		m_componentInstances.erase(handle);
	};
	AudioComponentPlugInInterface* object;
	try { object = factory(&description); }
	catch (const std::bad_alloc&) { rollback(); return memFullErr; }
	if (!object || !object->Open || !object->Close || !object->Lookup)
	{
		// No allocator or pre-Open disposal hook is specified for a malformed
		// plugin interface. Do not guess by calling Close on unopened storage.
		rollback();
		return invalidComponentID;
	}
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_componentInstances.at(handle).object = object;
	}

	// Open may query its component identity, but the handle cannot be disposed
	// or dispatched by another caller before Open returns.
	OSStatus status;
	try { status = object->Open(object, handle); }
	catch (const std::bad_alloc&) { status = memFullErr; }
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (status == noErr)
			m_componentInstances.at(handle).opening = false;
		else
			m_componentInstances.erase(handle);
	}
	if (status != noErr)
	{
		AUListenersForgetUnit(handle);
		return status;
	}
	*out = handle;
	return noErr;
}
catch (const std::bad_alloc&)
{
	if (out)
		*out = nullptr;
	return memFullErr;
}

OSStatus AudioComponentManager::dispose(AudioComponentInstance instance)
{
	ComponentInstanceData data;
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		auto it = m_componentInstances.find(instance);
		if (it == m_componentInstances.end() || it->second.opening)
			return badComponentInstance;
		data = std::move(it->second);
		m_componentInstances.erase(it);
	}
	// Detach first: Close may enumerate, instantiate or attempt self-disposal.
	// The local owner keeps bundle code alive through Close and releases outside
	// the registry lock. Callers still must serialize disposal against AU calls.
	AUListenersForgetUnit(instance);
	return data.object->Close(data.object);
}

AudioComponentPlugInInterface* AudioComponentManager::instanceInterface(AudioComponentInstance instance)
{
	std::lock_guard<std::mutex> lock(m_mutex);
	auto it = m_componentInstances.find(instance);
	if (it == m_componentInstances.end() || it->second.opening)
		return nullptr;

	return it->second.object;
}

AudioComponentManager::RegisteredComponent* AudioComponentManager::getById(AudioComponent component)
{
	auto itComp = m_components.find(component);
	if (itComp != m_components.end())
		return &itComp->second;
	return nullptr;
}

OSStatus AudioComponentManager::getDescription(AudioComponent c, AudioComponentDescription* out)
{
	if (!out)
		return paramErr;
	std::lock_guard<std::mutex> lock(m_mutex);
	RegisteredComponent* regd = getById(c);

	if (!regd)
		return invalidComponentID;

	*out = regd->desc;
	return noErr;
}

OSStatus AudioComponentManager::getName(AudioComponent c, std::string* name)
{
	if (!name)
		return paramErr;
	std::lock_guard<std::mutex> lock(m_mutex);
	RegisteredComponent* regd = getById(c);

	if (!regd)
		return invalidComponentID;

	*name = regd->name;
	return noErr;
}

OSStatus AudioComponentManager::getVersion(AudioComponent c, uint32_t* version)
{
	if (!version)
		return paramErr;
	std::lock_guard<std::mutex> lock(m_mutex);
	RegisteredComponent* regd = getById(c);

	if (!regd)
		return invalidComponentID;

	*version = regd->version;
	return noErr;
}

AudioComponent AudioComponentManager::getComponent(AudioComponentInstance instance)
{
	std::lock_guard<std::mutex> lock(m_mutex);
	auto it = m_componentInstances.find(instance);
	if (it == m_componentInstances.end())
		return nullptr;

	return it->second.component;
}
