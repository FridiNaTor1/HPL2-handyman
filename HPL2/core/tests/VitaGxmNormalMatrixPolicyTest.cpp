/* Focused host tests for the Vita affine normal-matrix fast path. */

#include "impl/VitaGxmNormalMatrixPolicy.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	bool Near(float a, float b, float epsilon = 1.0e-5f)
	{
		return std::fabs(a - b) <= epsilon;
	}

	hpl::cMatrixf Identity()
	{
		return hpl::cMatrixf(
			1.0f, 0.0f, 0.0f, 0.0f,
			0.0f, 1.0f, 0.0f, 0.0f,
			0.0f, 0.0f, 1.0f, 0.0f,
			0.0f, 0.0f, 0.0f, 1.0f);
	}

	void CheckInverseTranspose(const hpl::cMatrixf& aSource,
		const hpl::cMatrixf& aNormal, const std::string& asMessage)
	{
		for(int row = 0; row < 3; ++row)
		{
			for(int column = 0; column < 3; ++column)
			{
				float value = 0.0f;
				for(int element = 0; element < 3; ++element)
					value += aSource.m[element][row] *
						aNormal.m[element][column];
				Check(Near(value, row == column ? 1.0f : 0.0f),
					asMessage);
			}
		}
	}
}

int main()
{
	using namespace hpl;
	cMatrixf normal;
	Check(VitaGxmBuildAffineNormalMatrix(Identity(), normal),
		"identity transform has an inverse-transpose");
	for(int row = 0; row < 4; ++row)
		for(int column = 0; column < 4; ++column)
			Check(Near(normal.m[row][column], row == column ? 1.0f : 0.0f),
				"identity normal matrix remains identity");

	cMatrixf affine(
		2.0f, 0.5f, -0.25f, 12.0f,
		0.0f, 3.0f, 0.75f, -7.0f,
		0.25f, 0.0f, 4.0f, 3.0f,
		0.0f, 0.0f, 0.0f, 1.0f);
	Check(VitaGxmBuildAffineNormalMatrix(affine, normal),
		"general affine transform has an inverse-transpose");
	CheckInverseTranspose(affine, normal,
		"affine transpose multiplied by normal matrix is identity");
	Check(Near(normal.m[0][3], 0.0f) && Near(normal.m[1][3], 0.0f) &&
		Near(normal.m[2][3], 0.0f) && Near(normal.m[3][3], 1.0f),
		"translation is excluded from the normal matrix");

	cMatrixf rotation(
		0.0f, -1.0f, 0.0f, 0.0f,
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f);
	Check(VitaGxmBuildAffineNormalMatrix(rotation, normal),
		"orthonormal rotation has an inverse-transpose");
	for(int row = 0; row < 3; ++row)
		for(int column = 0; column < 3; ++column)
			Check(Near(normal.m[row][column], rotation.m[row][column]),
				"rotation normal matrix equals the source rotation");

	cMatrixf singular = Identity();
	singular.m[1][1] = 0.0f;
	normal = Identity();
	Check(!VitaGxmBuildAffineNormalMatrix(singular, normal),
		"singular affine transform is rejected");
	Check(Near(normal.m[0][0], 1.0f) && Near(normal.m[1][1], 1.0f) &&
		Near(normal.m[2][2], 1.0f),
		"singular rejection preserves the caller's deterministic fallback");

	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita GXM normal-matrix test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM normal-matrix tests passed\n";
	return EXIT_SUCCESS;
}
