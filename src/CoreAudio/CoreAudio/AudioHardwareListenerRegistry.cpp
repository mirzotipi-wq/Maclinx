// src/CoreAudio/CoreAudio/AudioHardwareListenerRegistry.cpp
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

#include "AudioHardwareListenerRegistry.h"
#include <algorithm>

void AudioHardwareListenerRegistry::add(uint32_t selector, void* proc, void* context, std::shared_ptr<void> owner)
{
	add(selector, kScopeWildcard, kElementWildcard, proc, context, std::move(owner));
}

void AudioHardwareListenerRegistry::remove(uint32_t selector, void* proc, void* context)
{
	remove(selector, kScopeWildcard, kElementWildcard, proc, context);
}

void AudioHardwareListenerRegistry::add(uint32_t selector, uint32_t scope, uint32_t element, void* proc, void* context,
	std::shared_ptr<void> owner)
{
	// Keep the pending owner alive until after the mutex is released, including
	// when map or list allocation throws and its destructor reenters the registry.
	Entry pending{proc, context, scope, element, std::move(owner)};
	std::lock_guard<std::mutex> lock(m_mutex);
	m_listeners[selector].push_back(std::move(pending));
}

void AudioHardwareListenerRegistry::remove(uint32_t selector, uint32_t scope, uint32_t element, void* proc, void* context)
{
	std::list<Entry> retired;
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		auto it = m_listeners.find(selector);
		if (it == m_listeners.end())
			return;
		auto& entries = it->second;
		for (auto entry = entries.begin(); entry != entries.end(); )
		{
			auto current = entry++;
			if (current->proc == proc && current->context == context
				&& current->scope == scope && current->element == element)
				retired.splice(retired.end(), entries, current);
		}
		if (it->second.empty())
			m_listeners.erase(it);
	}
	// Releasing a copied block can destroy captured objects and reenter the HAL.
	// Splicing needs no allocation. Drop retired owners only after releasing the
	// registry mutex, even under memory pressure while removing a registration.
}

void AudioHardwareListenerRegistry::fire(uint32_t selector, const std::function<void(void*, void*)>& cb) const
{
	fire(selector, kScopeWildcard, kElementWildcard, cb);
}

void AudioHardwareListenerRegistry::fire(uint32_t selector, uint32_t scope, uint32_t element,
	const std::function<void(void*, void*)>& cb) const
{
	std::vector<Entry> entries;
	{
		// A listener may add or remove listeners, so it runs without the lock held.
		std::lock_guard<std::mutex> lock(m_mutex);
		auto it = m_listeners.find(selector);
		if (it == m_listeners.end())
			return;
		entries.assign(it->second.begin(), it->second.end());
	}

	for (const Entry& e : entries)
	{
		const bool scopeMatches = e.scope == kScopeWildcard || scope == kScopeWildcard || e.scope == scope;
		const bool elementMatches = e.element == kElementWildcard || element == kElementWildcard || e.element == element;
		if (scopeMatches && elementMatches)
			cb(e.proc, e.context);
	}
}

bool AudioHardwareListenerRegistry::empty() const
{
	std::lock_guard<std::mutex> lock(m_mutex);
	for (const auto& entry : m_listeners)
	{
		if (!entry.second.empty())
			return false;
	}
	return true;
}
