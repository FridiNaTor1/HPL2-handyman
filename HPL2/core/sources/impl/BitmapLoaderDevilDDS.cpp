/*
 * Copyright © 2009-2020 Frictional Games
 * 
 * This file is part of Amnesia: The Dark Descent.
 * 
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. 

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "impl/BitmapLoaderDevilDDS.h"

#include "graphics/Bitmap.h"
#include "system/LowLevelSystem.h"
#include "system/String.h"
#include "graphics/LowLevelGraphics.h"

#include <limits>
#include <new>

namespace hpl {

	namespace {

		bool SelectDevilSubImage(unsigned int alImageId, bool abCubeMap, int alImage, int alMipMap)
		{
			ilBindImage(alImageId);

			// DDS cubemap sides live in DevIL's face chain, not its image chain.
			// Rebinding for every selection is required because the Active calls walk
			// from the currently selected sub-image.
			if(abCubeMap)
			{
				if(ilActiveFace((ILuint)alImage) == IL_FALSE) return false;
			}
			else
			{
				if(ilActiveImage((ILuint)alImage) == IL_FALSE) return false;
			}

			return ilActiveMipmap((ILuint)alMipMap) != IL_FALSE;
		}

	}

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cBitmapLoaderDevilDDS::cBitmapLoaderDevilDDS() : iBitmapLoaderDevil()
	{
		AddSupportedExtension("dds");
	}
	
	cBitmapLoaderDevilDDS::~cBitmapLoaderDevilDDS()
	{
		
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cBitmap* cBitmapLoaderDevilDDS::LoadBitmap(const tWString& asFile, tBitmapLoadFlag aFlags)
	{
		Initialize();

		//create image id
		unsigned int lImageId;
		ilGenImages(1,&lImageId);
		cBitmap *pBitmap = NULL;

		try
		{

			//Bind image
			ilBindImage(lImageId);

			//Make sure compressed data is kept
			ilSetInteger(IL_KEEP_DXTC_DATA, IL_TRUE);

			//Try and load the file.
			if(LoadDevilImageW(asFile)==false)
			{
				ilDeleteImages(1,&lImageId);
				return NULL;
			}

			////////////////////////////////////////
			//Get main image properties
			const int lNumOfExtraImages = ilGetInteger(IL_NUM_IMAGES);
			const int lNumOfExtraMipMaps = ilGetInteger(IL_NUM_MIPMAPS);
			int lCubeFlags = ilGetInteger(IL_IMAGE_CUBEFLAGS);
			const bool bIsCubeMap = lCubeFlags != 0;
			if(lNumOfExtraImages < 0 || lNumOfExtraMipMaps < 0 ||
				lNumOfExtraImages == std::numeric_limits<int>::max() ||
				lNumOfExtraMipMaps == std::numeric_limits<int>::max())
			{
				Error("Could not load DDS '%s': invalid image or mipmap count.\n",
					cString::To8Char(asFile).c_str());
				ilDeleteImages(1,&lImageId);
				return NULL;
			}

			int lNumOfImages = lNumOfExtraImages + 1; // DevIL excludes the base image.
			const int lNumOfMipMaps = lNumOfExtraMipMaps + 1; // The base level is mipmap zero.

			if(bIsCubeMap)
			{
				// Like images and mipmaps, IL_NUM_FACES excludes the base face.
				const int lNumOfExtraFaces = ilGetInteger(IL_NUM_FACES);
				if(lNumOfExtraFaces < 0 || lNumOfExtraFaces == std::numeric_limits<int>::max())
				{
					Error("Could not load DDS '%s': invalid cubemap face count.\n",
						cString::To8Char(asFile).c_str());
					ilDeleteImages(1,&lImageId);
					return NULL;
				}

				lNumOfImages = lNumOfExtraFaces + 1;
				if(lNumOfImages != 6)
				{
					Error("Could not load DDS '%s': cubemap has %d faces instead of 6.\n",
						cString::To8Char(asFile).c_str(), lNumOfImages);
					ilDeleteImages(1,&lImageId);
					return NULL;
				}
			}

			if(lNumOfImages <= 0 || lNumOfMipMaps <= 0)
			{
				Error("Could not load DDS '%s': invalid image or mipmap count.\n",
					cString::To8Char(asFile).c_str());
				ilDeleteImages(1,&lImageId);
				return NULL;
			}
			if(lNumOfImages > std::numeric_limits<int>::max() / lNumOfMipMaps)
			{
				Error("Could not load DDS '%s': image and mipmap count overflow.\n",
					cString::To8Char(asFile).c_str());
				ilDeleteImages(1,&lImageId);
				return NULL;
			}

			pBitmap = hplNew(cBitmap, () );

			//No need to setup if only one image and mipmap, data is already setup for that.
			if(lNumOfImages > 1 || lNumOfMipMaps > 1)
			{
				pBitmap->SetUpData(lNumOfImages, lNumOfMipMaps);
			}

			//Fet the size of image,
			cVector3l vSize;
			vSize.x = ilGetInteger(IL_IMAGE_WIDTH);
			vSize.y = ilGetInteger(IL_IMAGE_HEIGHT);
			vSize.z = ilGetInteger(IL_IMAGE_DEPTH);
			if(vSize.x <= 0 || vSize.y <= 0 || vSize.z <= 0)
			{
				Error("Could not load DDS '%s': invalid image dimensions %dx%dx%d.\n",
					cString::To8Char(asFile).c_str(), vSize.x, vSize.y, vSize.z);
				hplDelete(pBitmap);
				ilDeleteImages(1,&lImageId);
				return NULL;
			}
			pBitmap->SetSize(vSize);

			//Det properties on the pixel data
			int lBytesPerPixel = ilGetInteger(IL_IMAGE_BYTES_PER_PIXEL);
			ePixelFormat pixelFormat = DevilPixelFormatToHPL(ilGetInteger(IL_IMAGE_FORMAT));

			//Get the compression format used (if any)
			int lDXTFormat = ilGetInteger( IL_DXTC_DATA_FORMAT );

			/*Log("Image: %s\n",cString::To8Char(asFile).c_str());
			Log(" Number of mipmaps: %d\n",lNumOfMipMaps);
			Log(" Number of image: %d\n",lNumOfImages);
			Log(" Compression: %d\n",lDXTFormat != IL_DXT_NO_COMP);*/

			//////////////////////////////////////////////////
			// Load compressed image
			if(	lDXTFormat != IL_DXT_NO_COMP && //mpLowLevelGraphics->GetCaps(eGraphicCaps_TextureCompression_DXTC) &&
				(aFlags & eBitmapLoadFlag_ForceNoCompression)==0 )
			{
				ePixelFormat compressedPixelFormat = GetPixelFormatFromILDXT(lDXTFormat);
				if(compressedPixelFormat == ePixelFormat_Unknown)
				{
					Error("Could not load DDS '%s': unsupported DXTC format %d.\n",
						cString::To8Char(asFile).c_str(), lDXTFormat);
					hplDelete(pBitmap);
					ilDeleteImages(1,&lImageId);
					return NULL;
				}

				pBitmap->SetBytesPerPixel(lBytesPerPixel);
				pBitmap->SetIsCompressed(true);
				pBitmap->SetPixelFormat(compressedPixelFormat);

				for(int image=0; image< lNumOfImages; ++image)
				for(int mip=0; mip< lNumOfMipMaps; ++mip)
				{
					if(SelectDevilSubImage(lImageId, bIsCubeMap, image, mip) == false)
					{
						Error("Could not load DDS '%s': could not select image %d, mipmap %d.\n",
							cString::To8Char(asFile).c_str(), image, mip);
						hplDelete(pBitmap);
						ilDeleteImages(1,&lImageId);
						return NULL;
					}

					cBitmapData *pImage = pBitmap->GetData(image,mip);

					const ILuint lSize = ilGetDXTCData(NULL, 0, lDXTFormat);
					if(lSize == 0 || lSize > (ILuint)std::numeric_limits<int>::max())
					{
						Error("Could not load DDS '%s': invalid DXTC data size for image %d, mipmap %d.\n",
							cString::To8Char(asFile).c_str(), image, mip);
						hplDelete(pBitmap);
						ilDeleteImages(1,&lImageId);
						return NULL;
					}

					unsigned char *pData = hplNewArray(unsigned char,lSize);
					const ILuint lCopiedSize = ilGetDXTCData(pData, lSize, lDXTFormat);
					if(lCopiedSize != lSize)
					{
						hplDeleteArray(pData);
						Error("Could not load DDS: DXTC data for image %d, mipmap %d was short (%u of %u bytes).\n",
							image, mip, (unsigned int)lCopiedSize,
							(unsigned int)lSize);
						hplDelete(pBitmap);
						ilDeleteImages(1,&lImageId);
						return NULL;
					}

					pImage->mlSize = (int)lSize;
					pImage->mpData = pData;

					//int format = ilGetInteger( IL_DXTC_DATA_FORMAT );
					//Log("  %d bounds: %dx%d size: %d\n",mip,ilGetInteger(IL_IMAGE_WIDTH),ilGetInteger(IL_IMAGE_HEIGHT),lSize);

				}
			}
			//////////////////////////////////////////////////
			// Load uncompressed image
			else
			{
				pBitmap->SetBytesPerPixel(lBytesPerPixel);
				pBitmap->SetIsCompressed(false);
				pBitmap->SetPixelFormat(pixelFormat);

				for(int image=0; image< lNumOfImages; ++image)
				for(int mip=0; mip< lNumOfMipMaps; ++mip)
				{
					if(SelectDevilSubImage(lImageId, bIsCubeMap, image, mip) == false)
					{
						Error("Could not load DDS '%s': could not select image %d, mipmap %d.\n",
							cString::To8Char(asFile).c_str(), image, mip);
						hplDelete(pBitmap);
						ilDeleteImages(1,&lImageId);
						return NULL;
					}

					cBitmapData *pImage = pBitmap->GetData(image,mip);
					int lSize = ilGetInteger(IL_IMAGE_SIZE_OF_DATA);
					const unsigned char *pData = ilGetData();
					if(lSize <= 0 || pData == NULL)
					{
						Error("Could not load DDS '%s': invalid pixel data for image %d, mipmap %d.\n",
							cString::To8Char(asFile).c_str(), image, mip);
						hplDelete(pBitmap);
						ilDeleteImages(1,&lImageId);
						return NULL;
					}
					pImage->SetData(pData, lSize);
				}
			}


			ilDeleteImages(1,&lImageId);

			return pBitmap;
		}
		catch(const std::bad_alloc&)
		{
			if(pBitmap != NULL) hplDelete(pBitmap);
			ilDeleteImages(1,&lImageId);
			Error("Could not load DDS: out of memory while preparing texture data.\n");
			return NULL;
		}
	}

	//-----------------------------------------------------------------------


	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	ePixelFormat cBitmapLoaderDevilDDS::GetPixelFormatFromILDXT(int alDxtFormat)
	{
		switch(alDxtFormat)
		{
		case IL_DXT1:
		case IL_DXT1A:	return ePixelFormat_DXT1;
		case IL_DXT3:	return ePixelFormat_DXT3;
		case IL_DXT5:	return ePixelFormat_DXT5;
		}

		return ePixelFormat_Unknown;
	}

	//-----------------------------------------------------------------------
}
