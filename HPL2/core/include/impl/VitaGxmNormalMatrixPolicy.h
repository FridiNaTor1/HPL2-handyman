/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VITA_GXM_NORMAL_MATRIX_POLICY_H
#define HPL_VITA_GXM_NORMAL_MATRIX_POLICY_H

#include "math/MathTypes.h"

#include <cmath>

namespace hpl
{
	/**
	 * Builds the inverse-transpose of the upper-left affine 3x3 matrix.
	 *
	 * The legacy path called the general 4x4 adjugate/determinant routine for
	 * every submitted mesh even though translation is deliberately removed and
	 * the shader consumes only a mat3. This exact cofactor form avoids that work.
	 * Singular or non-finite transforms fail closed so the caller can use a
	 * deterministic identity fallback instead of uploading NaNs.
	 */
	inline bool VitaGxmBuildAffineNormalMatrix(const cMatrixf& aModelView,
		cMatrixf& aNormalMatrix)
	{
		const float a00 = aModelView.m[0][0];
		const float a01 = aModelView.m[0][1];
		const float a02 = aModelView.m[0][2];
		const float a10 = aModelView.m[1][0];
		const float a11 = aModelView.m[1][1];
		const float a12 = aModelView.m[1][2];
		const float a20 = aModelView.m[2][0];
		const float a21 = aModelView.m[2][1];
		const float a22 = aModelView.m[2][2];

		const float c00 = a11 * a22 - a12 * a21;
		const float c01 = a12 * a20 - a10 * a22;
		const float c02 = a10 * a21 - a11 * a20;
		const float determinant = a00 * c00 + a01 * c01 + a02 * c02;
		if(!std::isfinite(determinant) || std::fabs(determinant) <= 1.0e-8f)
			return false;

		const float inverseDeterminant = 1.0f / determinant;
		aNormalMatrix = cMatrixf(
			1.0f, 0.0f, 0.0f, 0.0f,
			0.0f, 1.0f, 0.0f, 0.0f,
			0.0f, 0.0f, 1.0f, 0.0f,
			0.0f, 0.0f, 0.0f, 1.0f);
		aNormalMatrix.m[0][0] = c00 * inverseDeterminant;
		aNormalMatrix.m[0][1] = c01 * inverseDeterminant;
		aNormalMatrix.m[0][2] = c02 * inverseDeterminant;
		aNormalMatrix.m[1][0] = (a02 * a21 - a01 * a22) * inverseDeterminant;
		aNormalMatrix.m[1][1] = (a00 * a22 - a02 * a20) * inverseDeterminant;
		aNormalMatrix.m[1][2] = (a01 * a20 - a00 * a21) * inverseDeterminant;
		aNormalMatrix.m[2][0] = (a01 * a12 - a02 * a11) * inverseDeterminant;
		aNormalMatrix.m[2][1] = (a02 * a10 - a00 * a12) * inverseDeterminant;
		aNormalMatrix.m[2][2] = (a00 * a11 - a01 * a10) * inverseDeterminant;
		return true;
	}
}

#endif // HPL_VITA_GXM_NORMAL_MATRIX_POLICY_H
