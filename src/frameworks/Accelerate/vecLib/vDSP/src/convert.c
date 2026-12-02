/*
 This file is part of Darling.

 Copyright (C) 2026 Darling Developers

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

#include <vDSP/vDSP.h>
#include <string.h>

/* Swap scalar representations through bytes: packed storage may be declared
 * as scalar or complex elements, at either precision. The caller supplies the
 * storage required by N and the strides, as for the other vDSP vector APIs. */
static void reverse_components(unsigned char* data, vDSP_Length first,
                               vDSP_Length count, size_t width)
{
	while (count > 1) {
		unsigned char saved[sizeof(float) > sizeof(double) ? sizeof(float) : sizeof(double)];
		unsigned char* a = data + first * width;
		unsigned char* b = data + (first + count - 1) * width;
		memcpy(saved, a, width);
		memcpy(a, b, width);
		memcpy(b, saved, width);
		++first;
		count -= 2;
	}
}

static void rotate_components(unsigned char* data, vDSP_Length first,
                              vDSP_Length left, vDSP_Length right, size_t width)
{
	reverse_components(data, first, left, width);
	reverse_components(data, first + left, right, width);
	reverse_components(data, first, left + right, width);
}

/* A divide-and-rotate permutation keeps contiguous same-buffer conversion
 * allocation-free, including odd lengths. Its inverse rotates before recursing. */
static void reorder_components(unsigned char* data, vDSP_Length count,
                               int to_split, size_t width)
{
	if (count < 2)
		return;
	const vDSP_Length left = count / 2, right = count - left;
	if (!to_split)
		rotate_components(data, left, right, left, width);
	reorder_components(data, left, to_split, width);
	reorder_components(data + 2 * left * width, right, to_split, width);
	if (to_split)
		rotate_components(data, left, left, right, width);
}

/* Public contracts: developer.apple.com/documentation/accelerate/vdsp_ctoz,
 * vdsp_ztoc and vdsp-library. The stride of DSPComplex counts floats.
 * The packed same-buffer case is the full real-then-imaginary layout with
 * IC=2 and IZ=1; arbitrary shifted or partial overlaps are not handled. */
void vDSP_ctoz(const DSPComplex* __C, vDSP_Stride __IC, const DSPSplitComplex* __Z, vDSP_Stride __IZ, vDSP_Length __N)
{
	if (__N == 0)
		return;
	if (__IC == 2 && __IZ == 1 &&
	    (const void*)__Z->realp == (const void*)__C &&
	    (const void*)__Z->imagp == (const unsigned char*)__C + __N * sizeof(float)) {
		reorder_components((unsigned char*)__Z->realp, __N, 1, sizeof(float));
		return;
	}
	for (vDSP_Length n = 0; n < __N; n++)
	{
		const DSPComplex value = __C[(long) n * __IC / 2];
		__Z->realp[(long) n * __IZ] = value.real;
		__Z->imagp[(long) n * __IZ] = value.imag;
	}
}

void vDSP_ztoc(const DSPSplitComplex* __Z, vDSP_Stride __IZ, DSPComplex* __C, vDSP_Stride __IC, vDSP_Length __N)
{
	if (__N == 0)
		return;
	if (__IC == 2 && __IZ == 1 &&
	    (const void*)__Z->realp == (const void*)__C &&
	    (const void*)__Z->imagp == (const unsigned char*)__C + __N * sizeof(float)) {
		reorder_components((unsigned char*)__C, __N, 0, sizeof(float));
		return;
	}
	for (vDSP_Length n = 0; n < __N; n++)
	{
		DSPComplex* value = &__C[(long) n * __IC / 2];
		value->real = __Z->realp[(long) n * __IZ];
		value->imag = __Z->imagp[(long) n * __IZ];
	}
}

/* Public contracts: developer.apple.com/documentation/accelerate/vdsp_ctozd,
 * vdsp_ztocd, controlling-vdsp-operations-with-stride, and vdsp-library.
 * Interleaved strides count scalar components (2 for adjacent complex values).
 * Supported overlap: forward packed real-then-imaginary planes (IC=2, IZ=1)
 * sharing the whole interleaved buffer, and component-identical views. Other
 * shifted, partial, or differently strided overlaps are not handled here. */
void vDSP_ctozD(const DSPDoubleComplex* __C, vDSP_Stride __IC,
               const DSPDoubleSplitComplex* __Z, vDSP_Stride __IZ,
               vDSP_Length __N)
{
	if (__N == 0)
		return;
	if (__IC == 2 && __IZ == 1 &&
	    (const void*)__Z->realp == (const void*)__C &&
	    (const void*)__Z->imagp == (const unsigned char*)__C + __N * sizeof(double)) {
		reorder_components((unsigned char*)__Z->realp, __N, 1, sizeof(double));
		return;
	}
	for (vDSP_Length n = 0; n < __N; ++n) {
		const DSPDoubleComplex value = __C[(vDSP_Stride)n * (__IC / 2)];
		__Z->realp[(vDSP_Stride)n * __IZ] = value.real;
		__Z->imagp[(vDSP_Stride)n * __IZ] = value.imag;
	}
}

void vDSP_ztocD(const DSPDoubleSplitComplex* __Z, vDSP_Stride __IZ,
               DSPDoubleComplex* __C, vDSP_Stride __IC, vDSP_Length __N)
{
	if (__N == 0)
		return;
	if (__IC == 2 && __IZ == 1 &&
	    (const void*)__Z->realp == (const void*)__C &&
	    (const void*)__Z->imagp == (const unsigned char*)__C + __N * sizeof(double)) {
		reorder_components((unsigned char*)__C, __N, 0, sizeof(double));
		return;
	}
	for (vDSP_Length n = 0; n < __N; ++n) {
		/* Read both components before writing a possibly identical view. */
		const double real = __Z->realp[(vDSP_Stride)n * __IZ];
		const double imag = __Z->imagp[(vDSP_Stride)n * __IZ];
		DSPDoubleComplex* value = &__C[(vDSP_Stride)n * (__IC / 2)];
		value->real = real;
		value->imag = imag;
	}
}

// __Conjugate is 1 for A * B, and -1 for conj(A) * B.
void vDSP_zvmul(const DSPSplitComplex* __A, vDSP_Stride __IA, const DSPSplitComplex* __B, vDSP_Stride __IB, const DSPSplitComplex* __C, vDSP_Stride __IC, vDSP_Length __N, int __Conjugate)
{
	const float sign = __Conjugate < 0 ? -1.0f : 1.0f;

	for (vDSP_Length n = 0; n < __N; n++)
	{
		const float ar = __A->realp[(long) n * __IA], ai = sign * __A->imagp[(long) n * __IA];
		const float br = __B->realp[(long) n * __IB], bi = __B->imagp[(long) n * __IB];

		__C->realp[(long) n * __IC] = ar * br - ai * bi;
		__C->imagp[(long) n * __IC] = ar * bi + ai * br;
	}
}
