/*
 This file is part of Darling.

 Copyright (C) 2026 Lubos Dolezel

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

#include <CoreMedia/CMTimeMapping.h>

const CMTimeMapping kCMTimeMappingInvalid = { 0 };

CMTimeMapping CMTimeMappingMake(CMTimeRange source, CMTimeRange target)
{
	if (source.duration.epoch != 0 || target.duration.epoch != 0)
		return kCMTimeMappingInvalid;
	CMTimeMapping mapping = { source, target };
	return mapping;
}

CMTimeMapping CMTimeMappingMakeEmpty(CMTimeRange target)
{
	if (target.duration.epoch != 0)
		return kCMTimeMappingInvalid;
	CMTimeMapping mapping = { kCMTimeRangeInvalid, target };
	return mapping;
}
