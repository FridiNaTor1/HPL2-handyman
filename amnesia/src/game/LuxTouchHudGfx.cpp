/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxTouchHudGfx.h"

#if defined(__ANDROID__)

#include "LuxTouchHudVisualPolicy.h"

#include "graphics/Bitmap.h"
#include "gui/Gui.h"
#include "gui/GuiGfxElement.h"
#include "resources/ImageManager.h"
#include "resources/Resources.h"

cGuiGfxElement* LuxCreateTouchControlBacking(cGui* apGui)
{
	if(apGui == NULL || apGui->GetResources() == NULL) return NULL;

	const int lSize = LuxTouchControlBackingResolution();
	cBitmap bitmap;
	bitmap.CreateData(cVector3l(lSize, lSize, 1), ePixelFormat_RGBA, 0, 0);
	cBitmapData* pBitmapData = bitmap.GetData(0, 0);
	if(pBitmapData == NULL || pBitmapData->mpData == NULL) return NULL;

	for(int y = 0; y < lSize; ++y)
	{
		for(int x = 0; x < lSize; ++x)
		{
			const int lOffset = (y * lSize + x) * 4;
			const float fAlpha = LuxTouchControlBackingAlpha(x, y, lSize);
			pBitmapData->mpData[lOffset + 0] = 255;
			pBitmapData->mpData[lOffset + 1] = 255;
			pBitmapData->mpData[lOffset + 2] = 255;
			pBitmapData->mpData[lOffset + 3] =
				(unsigned char)(fAlpha * 255.0f + 0.5f);
		}
	}

	cImageManager* pImageManager = apGui->GetResources()->GetImageManager();
	if(pImageManager == NULL) return NULL;
	cFrameSubImage* pImage = pImageManager->CreateFromBitmap(
		"hpl_touch_control_backing", &bitmap);
	if(pImage == NULL) return NULL;

	cGuiGfxElement* pGfx = apGui->CreateGfxFilledRect(
		cColor(1, 1), eGuiMaterial_Alpha);
	pGfx->AddImage(pImage);
	return pGfx;
}

#endif
