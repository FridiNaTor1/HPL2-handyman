/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "system/SerializeClass.h"

#include "impl/tinyXML/tinyxml.h"
#include "system/Container.h"
#include "system/Platform.h"
#include "system/String.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <list>
#include <stdexcept>
#include <string>

namespace hpl
{
	class cSerializeStreamLeaf : public iSerializable
	{
		kSerializableClassInit(cSerializeStreamLeaf)

	public:
		cSerializeStreamLeaf() : mlNumber(0), mbFlag(false) {}
		~cSerializeStreamLeaf() { ++mlDestructionCount; }

		static int mlDestructionCount;

		int mlNumber;
		bool mbFlag;
		tString msText;
	};

	int cSerializeStreamLeaf::mlDestructionCount = 0;

	class cSerializeStreamRoot : public iSerializable
	{
		kSerializableClassInit(cSerializeStreamRoot)

	public:
		cSerializeStreamRoot() : mbEnabled(false), mlCount(0), mfRatio(0),
			mpLeaf(NULL)
		{
			for(size_t i = 0; i < 3; ++i)
			{
				mvNumbers[i] = 0;
				mvLeafPointers[i] = NULL;
			}
		}

		~cSerializeStreamRoot()
		{
			ClearOwnedPointers();
		}

		void ClearOwnedPointers()
		{
			hplDelete(mpLeaf);
			mpLeaf = NULL;
			for(size_t i = 0; i < 3; ++i)
			{
				hplDelete(mvLeafPointers[i]);
				mvLeafPointers[i] = NULL;
			}
			for(size_t i = 0; i < mvLeafPointerContainer.mvVector.size(); ++i)
				hplDelete(mvLeafPointerContainer.mvVector[i]);
			mvLeafPointerContainer.Clear();
		}

		bool mbEnabled;
		int mlCount;
		float mfRatio;
		tString msEscaped;
		tWString mwsWide;
		cSerializeStreamLeaf mLeaf;
		cSerializeStreamLeaf *mpLeaf;
		int mvNumbers[3];
		cSerializeStreamLeaf mvLeaves[2];
		cSerializeStreamLeaf *mvLeafPointers[3];
		cContainerVec<int> mvNumberContainer;
		cContainerList<cSerializeStreamLeaf> mvLeafContainer;
		cContainerVec<cSerializeStreamLeaf*> mvLeafPointerContainer;

	private:
		cSerializeStreamRoot(const cSerializeStreamRoot&);
		cSerializeStreamRoot& operator=(const cSerializeStreamRoot&);
	};

	class cThrowingIterator : public iContainerIterator
	{
	public:
		cThrowingIterator() : mbHasNext(true) {}
		~cThrowingIterator() { ++mlDestructionCount; }

		static int mlDestructionCount;

	protected:
		bool HasNext() { return mbHasNext; }
		void *NextPtr()
		{
			mbHasNext = false;
			throw std::runtime_error("injected iterator failure");
		}

	private:
		bool mbHasNext;
	};

	int cThrowingIterator::mlDestructionCount = 0;

	class cThrowingContainer : public iContainer
	{
	public:
		size_t Size() { return 1; }
		void Clear() {}

	protected:
		void AddVoidPtr(void**) {}
		void AddVoidClass(void*) {}
		iContainerIterator *CreateIteratorPtr()
		{
			return hplNew(cThrowingIterator, ());
		}
	};

	class cThrowingSerializeRoot : public iSerializable
	{
		kSerializableClassInit(cThrowingSerializeRoot)

	public:
		cThrowingContainer mValues;
	};

	kBeginSerializeBase(cSerializeStreamLeaf)
		kSerializeVar(mlNumber, eSerializeType_Int32)
		kSerializeVar(mbFlag, eSerializeType_Bool)
		kSerializeVar(msText, eSerializeType_String)
	kEndSerialize()

	kBeginSerializeBase(cSerializeStreamRoot)
		kSerializeVar(mbEnabled, eSerializeType_Bool)
		kSerializeVar(mlCount, eSerializeType_Int32)
		kSerializeVar(mfRatio, eSerializeType_Float32)
		kSerializeVar(msEscaped, eSerializeType_String)
		kSerializeVar(mwsWide, eSerializeType_WString)
		kSerializeVar(mLeaf, eSerializeType_Class)
		kSerializeVar(mpLeaf, eSerializeType_ClassPointer)
		kSerializeVarArray(mvNumbers, eSerializeType_Int32, 3)
		kSerializeVarArray(mvLeaves, eSerializeType_Class, 2)
		kSerializeVarArray(mvLeafPointers, eSerializeType_ClassPointer, 3)
		kSerializeVarContainer(mvNumberContainer, eSerializeType_Int32)
		kSerializeClassContainer(mvLeafContainer, cSerializeStreamLeaf,
			eSerializeType_Class)
		kSerializeClassContainer(mvLeafPointerContainer, cSerializeStreamLeaf,
			eSerializeType_ClassPointer)
	kEndSerialize()

	kBeginSerializeBase(cThrowingSerializeRoot)
		kSerializeVarContainer(mValues, eSerializeType_Int32)
	kEndSerialize()
}

namespace
{
	bool Expect(bool abCondition, const char *apMessage)
	{
		if(abCondition) return true;
		std::cerr << apMessage << '\n';
		return false;
	}

	void SetLeaf(hpl::cSerializeStreamLeaf &aLeaf, int alNumber,
		bool abFlag, const char *apText)
	{
		aLeaf.mlNumber = alNumber;
		aLeaf.mbFlag = abFlag;
		aLeaf.msText = apText;
	}

	void Populate(hpl::cSerializeStreamRoot &aRoot)
	{
		aRoot.mbEnabled = true;
		aRoot.mlCount = -31415;
		aRoot.mfRatio = 1.25f;
		aRoot.msEscaped = "root & <tag> > \"quoted\" 'single'\nnext\tcolumn";
		aRoot.mwsWide = L"wide ";
		aRoot.mwsWide += static_cast<wchar_t>(0x03a9);
		SetLeaf(aRoot.mLeaf, 7, true, "embedded & <leaf>");
		aRoot.mpLeaf = hplNew(hpl::cSerializeStreamLeaf, ());
		SetLeaf(*aRoot.mpLeaf, 8, false, "pointer \"leaf\"");

		for(size_t i = 0; i < 3; ++i)
		{
			aRoot.mvNumbers[i] = static_cast<int>(i * 11) - 5;
			aRoot.mvLeafPointers[i] = hplNew(hpl::cSerializeStreamLeaf, ());
			SetLeaf(*aRoot.mvLeafPointers[i], 30 + static_cast<int>(i),
				i % 2 == 0, i == 1 ? "array & middle" : "array edge");
		}
		SetLeaf(aRoot.mvLeaves[0], 20, false, "class array zero");
		SetLeaf(aRoot.mvLeaves[1], 21, true, "class array one");

		aRoot.mvNumberContainer.Add(42);
		aRoot.mvNumberContainer.Add(-9);
		hpl::cSerializeStreamLeaf leaf;
		SetLeaf(leaf, 50, true, "class container first");
		aRoot.mvLeafContainer.Add(leaf);
		SetLeaf(leaf, 51, false, "class container second");
		aRoot.mvLeafContainer.Add(leaf);
		for(int i = 0; i < 2; ++i)
		{
			hpl::cSerializeStreamLeaf *pLeaf =
				hplNew(hpl::cSerializeStreamLeaf, ());
			SetLeaf(*pLeaf, 60 + i, i == 0, "pointer container");
			aRoot.mvLeafPointerContainer.Add(pLeaf);
		}
	}

	void SeedDestination(hpl::cSerializeStreamRoot &aRoot)
	{
		aRoot.mpLeaf = hplNew(hpl::cSerializeStreamLeaf, ());
		for(size_t i = 0; i < 3; ++i)
			aRoot.mvLeafPointers[i] = hplNew(hpl::cSerializeStreamLeaf, ());
		hpl::cSerializeStreamLeaf *pOld =
			hplNew(hpl::cSerializeStreamLeaf, ());
		aRoot.mvLeafPointerContainer.Add(pOld);
	}

	bool EqualLeaf(const hpl::cSerializeStreamLeaf &aLeft,
		const hpl::cSerializeStreamLeaf &aRight)
	{
		return aLeft.mlNumber == aRight.mlNumber &&
			aLeft.mbFlag == aRight.mbFlag && aLeft.msText == aRight.msText;
	}

	bool EqualRoot(const hpl::cSerializeStreamRoot &aLeft,
		const hpl::cSerializeStreamRoot &aRight)
	{
		if(aLeft.mbEnabled != aRight.mbEnabled ||
			aLeft.mlCount != aRight.mlCount ||
			aLeft.mfRatio != aRight.mfRatio ||
			aLeft.msEscaped != aRight.msEscaped ||
			aLeft.mwsWide != aRight.mwsWide ||
			!EqualLeaf(aLeft.mLeaf, aRight.mLeaf) ||
			aLeft.mpLeaf == NULL || aRight.mpLeaf == NULL ||
			!EqualLeaf(*aLeft.mpLeaf, *aRight.mpLeaf)) return false;

		for(size_t i = 0; i < 3; ++i)
		{
			if(aLeft.mvNumbers[i] != aRight.mvNumbers[i] ||
				aLeft.mvLeafPointers[i] == NULL ||
				aRight.mvLeafPointers[i] == NULL ||
				!EqualLeaf(*aLeft.mvLeafPointers[i],
					*aRight.mvLeafPointers[i])) return false;
		}
		for(size_t i = 0; i < 2; ++i)
			if(!EqualLeaf(aLeft.mvLeaves[i], aRight.mvLeaves[i])) return false;

		if(aLeft.mvNumberContainer.mvVector !=
			aRight.mvNumberContainer.mvVector ||
			aLeft.mvLeafContainer.mvVector.size() !=
				aRight.mvLeafContainer.mvVector.size() ||
			aLeft.mvLeafPointerContainer.mvVector.size() !=
				aRight.mvLeafPointerContainer.mvVector.size()) return false;

		std::list<hpl::cSerializeStreamLeaf>::const_iterator leftIt =
			aLeft.mvLeafContainer.mvVector.begin();
		std::list<hpl::cSerializeStreamLeaf>::const_iterator rightIt =
			aRight.mvLeafContainer.mvVector.begin();
		for(; leftIt != aLeft.mvLeafContainer.mvVector.end(); ++leftIt, ++rightIt)
			if(!EqualLeaf(*leftIt, *rightIt)) return false;
		for(size_t i = 0; i < aLeft.mvLeafPointerContainer.mvVector.size(); ++i)
		{
			if(aLeft.mvLeafPointerContainer.mvVector[i] == NULL ||
				aRight.mvLeafPointerContainer.mvVector[i] == NULL ||
				!EqualLeaf(*aLeft.mvLeafPointerContainer.mvVector[i],
					*aRight.mvLeafPointerContainer.mvVector[i])) return false;
		}
		return true;
	}

	std::string ReadFile(const char *apPath)
	{
		std::ifstream input(apPath, std::ios::in | std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(input),
			std::istreambuf_iterator<char>());
	}

	bool EqualElements(const TiXmlElement *apLeft, const TiXmlElement *apRight)
	{
		if(apLeft == NULL || apRight == NULL)
			return apLeft == apRight;
		if(std::string(apLeft->Value()) != apRight->Value()) return false;

		const TiXmlAttribute *pLeftAttribute = apLeft->FirstAttribute();
		const TiXmlAttribute *pRightAttribute = apRight->FirstAttribute();
		for(; pLeftAttribute != NULL;
			pLeftAttribute = pLeftAttribute->Next())
		{
			const char *pValue = apRight->Attribute(pLeftAttribute->Name());
			if(pValue == NULL || pLeftAttribute->ValueStr() != pValue) return false;
		}
		for(; pRightAttribute != NULL;
			pRightAttribute = pRightAttribute->Next())
		{
			if(apLeft->Attribute(pRightAttribute->Name()) == NULL) return false;
		}

		const TiXmlElement *pLeftChild = apLeft->FirstChildElement();
		const TiXmlElement *pRightChild = apRight->FirstChildElement();
		while(pLeftChild != NULL && pRightChild != NULL)
		{
			if(!EqualElements(pLeftChild, pRightChild)) return false;
			pLeftChild = pLeftChild->NextSiblingElement();
			pRightChild = pRightChild->NextSiblingElement();
		}
		return pLeftChild == NULL && pRightChild == NULL;
	}

	bool WriteFile(const char *apPath, const char *apText)
	{
		std::ofstream output(apPath, std::ios::out | std::ios::binary |
			std::ios::trunc);
		output << apText;
		return output.good();
	}
}

namespace
{
int RunSerializeClassStreamingTests()
{
	const char *pDomPath = "SerializeClassStreamingTest-dom.xml";
	const char *pStreamPath = "SerializeClassStreamingTest-stream.xml";
	const char *pEmptyDomPath = "SerializeClassStreamingTest-empty-dom.xml";
	const char *pEmptyStreamPath = "SerializeClassStreamingTest-empty-stream.xml";
	const char *pFailurePath = "SerializeClassStreamingTest-failure.xml";
	const char *pMalformedPath = "SerializeClassStreamingTest-malformed.xml";
	const hpl::tWString sDomPath = hpl::cString::To16Char(pDomPath);
	const hpl::tWString sStreamPath = hpl::cString::To16Char(pStreamPath);
	const hpl::tWString sEmptyDomPath = hpl::cString::To16Char(pEmptyDomPath);
	const hpl::tWString sEmptyStreamPath =
		hpl::cString::To16Char(pEmptyStreamPath);
	const hpl::tWString sFailurePath = hpl::cString::To16Char(pFailurePath);
	const hpl::tWString sMalformedPath = hpl::cString::To16Char(pMalformedPath);
	hpl::cPlatform::RemoveFile(sDomPath);
	hpl::cPlatform::RemoveFile(sStreamPath);
	hpl::cPlatform::RemoveFile(sEmptyDomPath);
	hpl::cPlatform::RemoveFile(sEmptyStreamPath);
	hpl::cPlatform::RemoveFile(sFailurePath);
	hpl::cPlatform::RemoveFile(sMalformedPath);
	hpl::cPlatform::RemoveFile(sStreamPath + _W(".tmp"));
	hpl::cPlatform::RemoveFile(sFailurePath + _W(".tmp"));

	hpl::cSerializeStreamRoot source;
	Populate(source);
	if(!Expect(hpl::cSerializeClass::SaveToFile(&source, sDomPath,
		"save_root", false), "DOM serialization failed")) return 1;
	if(!Expect(WriteFile(pStreamPath, "previous valid save"),
		"could not seed the streaming destination")) return 1;
	if(!Expect(hpl::cSerializeClass::SaveToFileStreaming(&source,
		sStreamPath, "save_root"), "streaming serialization failed")) return 1;

	const std::string sDom = ReadFile(pDomPath);
	const std::string sStream = ReadFile(pStreamPath);
	if(!Expect(sDom == sStream,
		"populated DOM and streaming XML formats differ byte-for-byte")) return 1;
	if(!Expect(sStream.find("&amp;") != std::string::npos &&
		sStream.find("&lt;") != std::string::npos &&
		sStream.find("&gt;") != std::string::npos &&
		sStream.find("&quot;") != std::string::npos &&
		sStream.find("&apos;") != std::string::npos &&
		sStream.find("&#x0A;") != std::string::npos &&
		sStream.find("&#x09;") != std::string::npos,
		"XML-special or control characters were not escaped")) return 1;

	TiXmlDocument domDocument;
	TiXmlDocument streamDocument;
	if(!Expect(domDocument.LoadFile(pDomPath) &&
		streamDocument.LoadFile(pStreamPath), "serialized XML did not parse")) return 1;
	if(!Expect(EqualElements(domDocument.RootElement(),
		streamDocument.RootElement()),
		"DOM and streaming XML are not semantically equivalent")) return 1;

	// Empty containers and null class pointers use self-closing tags in the
	// retained DOM and explicit start/end tags in the stream. Verify that this
	// formatting difference remains schema-equivalent.
	hpl::cSerializeStreamRoot emptySource;
	if(!Expect(hpl::cSerializeClass::SaveToFile(&emptySource, sEmptyDomPath,
		"save_root", false), "empty DOM serialization failed")) return 1;
	if(!Expect(hpl::cSerializeClass::SaveToFileStreaming(&emptySource,
		sEmptyStreamPath, "save_root"),
		"empty streaming serialization failed")) return 1;
	TiXmlDocument emptyDomDocument;
	TiXmlDocument emptyStreamDocument;
	if(!Expect(emptyDomDocument.LoadFile(pEmptyDomPath) &&
		emptyStreamDocument.LoadFile(pEmptyStreamPath) &&
		EqualElements(emptyDomDocument.RootElement(),
			emptyStreamDocument.RootElement()),
		"empty DOM and streaming XML are not semantically equivalent")) return 1;

	hpl::cSerializeStreamRoot domLoaded;
	hpl::cSerializeStreamRoot streamLoaded;
	SeedDestination(domLoaded);
	SeedDestination(streamLoaded);
	const int lDestructionsBeforeLoad =
		hpl::cSerializeStreamLeaf::mlDestructionCount;
	if(!Expect(hpl::cSerializeClass::LoadFromFile(&domLoaded, sDomPath, false),
		"DOM output did not load")) return 1;
	if(!Expect(hpl::cSerializeStreamLeaf::mlDestructionCount >
		lDestructionsBeforeLoad,
		"polymorphic serializer cleanup skipped derived destructors")) return 1;
	if(!Expect(hpl::cSerializeClass::LoadFromFile(&streamLoaded,
		sStreamPath, false), "streaming output did not load")) return 1;
	if(!Expect(EqualRoot(source, domLoaded) && EqualRoot(source, streamLoaded),
		"serialized data did not round-trip")) return 1;

	if(!Expect(WriteFile(pFailurePath, "previous valid save"),
		"could not seed the failure destination")) return 1;
	hpl::cThrowingIterator::mlDestructionCount = 0;
	hpl::cThrowingSerializeRoot throwingRoot;
	if(!Expect(!hpl::cSerializeClass::SaveToFileStreaming(&throwingRoot,
		sFailurePath, "save_root"), "injected streaming failure succeeded")) return 1;
	if(!Expect(ReadFile(pFailurePath) == "previous valid save",
		"failed streaming save replaced the prior valid save")) return 1;
	if(!Expect(!hpl::cPlatform::FileExists(sFailurePath + _W(".tmp")),
		"failed streaming save left its temporary file behind")) return 1;
	if(!Expect(hpl::cThrowingIterator::mlDestructionCount == 1,
		"throwing container iterator leaked")) return 1;

	if(!Expect(WriteFile(pMalformedPath, "<not-closed"),
		"could not seed malformed XML")) return 1;
	hpl::cSerializeStreamRoot malformedDestination;
	if(!Expect(!hpl::cSerializeClass::LoadFromFile(&malformedDestination,
		sMalformedPath, false), "malformed XML load unexpectedly succeeded")) return 1;

	hpl::cPlatform::RemoveFile(sDomPath);
	hpl::cPlatform::RemoveFile(sStreamPath);
	hpl::cPlatform::RemoveFile(sEmptyDomPath);
	hpl::cPlatform::RemoveFile(sEmptyStreamPath);
	hpl::cPlatform::RemoveFile(sFailurePath);
	hpl::cPlatform::RemoveFile(sMalformedPath);
	std::cout << "SerializeClass streaming tests passed\n";
	return 0;
}
}

#if defined(_WIN32)
int main()
{
	return RunSerializeClassStreamingTests();
}
#else
int hplMain(const hpl::tString&)
{
	return RunSerializeClassStreamingTests();
}
#endif
