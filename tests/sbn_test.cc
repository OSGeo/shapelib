#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <cstdint>
#include <limits>
#include <vector>

#include <gtest/gtest.h>
#include "shapefil.h"

namespace fs = std::filesystem;

namespace
{
static const auto kTestData = fs::path{"shape_eg_data"};

void WriteU32BE(std::vector<uint8_t> &bytes, size_t offset, uint32_t value)
{
    bytes[offset + 0] = static_cast<uint8_t>(value >> 24);
    bytes[offset + 1] = static_cast<uint8_t>(value >> 16);
    bytes[offset + 2] = static_cast<uint8_t>(value >> 8);
    bytes[offset + 3] = static_cast<uint8_t>(value);
}

void WriteDoubleBE(std::vector<uint8_t> &bytes, size_t offset, double value)
{
    uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    for (int i = 0; i < 8; ++i)
        bytes[offset + i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
}

std::vector<uint8_t> MakeSBNHeader(double minX, double minY, double maxX,
                                   double maxY, int32_t shapeCount,
                                   int32_t binId, int32_t nodeDescSize)
{
    std::vector<uint8_t> header(108, 0);
    const uint8_t magic[] = {0x00, 0x00, 0x27, 0x0A, 0xFF, 0xFF, 0xFE, 0x70};
    std::memcpy(header.data(), magic, sizeof(magic));
    WriteU32BE(header, 28, static_cast<uint32_t>(shapeCount));
    WriteDoubleBE(header, 32, minX);
    WriteDoubleBE(header, 40, minY);
    WriteDoubleBE(header, 48, maxX);
    WriteDoubleBE(header, 56, maxY);
    WriteU32BE(header, 100, static_cast<uint32_t>(binId));
    WriteU32BE(header, 104, static_cast<uint32_t>(nodeDescSize));
    return header;
}

TEST(SBNOpenDiskTree, OpenDoesNotExist_rb)
{
    const auto handle = SBNOpenDiskTree("/does/not/exist.sbn", nullptr);
    ASSERT_EQ(nullptr, handle);
}

// Note: this shapefile contains only 4 shapes. That is not exercising
// the SBN code much...
TEST(SBNOpenDiskTree, NominalSmallSBN)
{
    const auto filename = kTestData / "CoHI_GCS12.sbn";
    const auto handle = SBNOpenDiskTree(filename.string().c_str(), nullptr);
    ASSERT_NE(nullptr, handle);

    {
        double adfMin[] = {-180, -90};
        double adfMax[] = {180, 90};
        int nShapeCount = 0;
        int *panIds = SBNSearchDiskTree(handle, adfMin, adfMax, &nShapeCount);
        EXPECT_EQ(nShapeCount, 4);
        EXPECT_NE(panIds, nullptr);
        if (nShapeCount == 0)
        {
            EXPECT_EQ(panIds[0], 0);
            EXPECT_EQ(panIds[1], 1);
            EXPECT_EQ(panIds[2], 2);
            EXPECT_EQ(panIds[3], 3);
        }

        SBNSearchFreeIds(panIds);
    }

    {
        double adfMin[] = {170, -90};
        double adfMax[] = {180, 90};
        int nShapeCount = 0;
        int *panIds = SBNSearchDiskTree(handle, adfMin, adfMax, &nShapeCount);
        EXPECT_EQ(nShapeCount, 0);
        SBNSearchFreeIds(panIds);
    }

    {
        double adfMin[] = {-156.05722, 19.742536};
        double adfMax[] = {-156.05722, 19.742536};
        int nShapeCount = 0;
        int *panIds = SBNSearchDiskTree(handle, adfMin, adfMax, &nShapeCount);
        EXPECT_EQ(nShapeCount, 1);
        if (nShapeCount == 1)
        {
            EXPECT_EQ(panIds[0], 0);
        }
        SBNSearchFreeIds(panIds);
    }

    {
        double adfMin[] = {-158.277679, 21.578789};
        double adfMax[] = {-158.277679, 21.578789};
        int nShapeCount = 0;
        int *panIds = SBNSearchDiskTree(handle, adfMin, adfMax, &nShapeCount);
        EXPECT_EQ(nShapeCount, 1);
        if (nShapeCount == 1)
        {
            EXPECT_EQ(panIds[0], 1);
        }
        SBNSearchFreeIds(panIds);
    }

    SBNCloseDiskTree(handle);
}

TEST(SBNOpenDiskTree, RejectsNonFiniteExtent)
{
    const auto path = fs::temp_directory_path() / "shapelib_sbn_nan_extent.sbn";
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto header = MakeSBNHeader(nan, nan, nan, nan, 0, 1, 0);
    {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char *>(header.data()),
                  static_cast<std::streamsize>(header.size()));
    }
    const auto handle = SBNOpenDiskTree(path.string().c_str(), nullptr);
    EXPECT_EQ(nullptr, handle);
    if (handle != nullptr)
        SBNCloseDiskTree(handle);
    std::error_code ec;
    fs::remove(path, ec);
}

TEST(SBNSearchDiskTree, RejectsNonFiniteBounds)
{
    const auto filename = kTestData / "CoHI_GCS12.sbn";
    const auto handle = SBNOpenDiskTree(filename.string().c_str(), nullptr);
    ASSERT_NE(nullptr, handle);

    const double nan = std::numeric_limits<double>::quiet_NaN();
    double adfMinNaN[] = {nan, -90};
    double adfMax[] = {180, 90};
    int nShapeCount = -1;
    int *panIds = SBNSearchDiskTree(handle, adfMinNaN, adfMax, &nShapeCount);
    EXPECT_EQ(nullptr, panIds);
    EXPECT_EQ(0, nShapeCount);
    SBNSearchFreeIds(panIds);

    double adfMin[] = {-180, -90};
    double adfMaxNaN[] = {180, nan};
    nShapeCount = -1;
    panIds = SBNSearchDiskTree(handle, adfMin, adfMaxNaN, &nShapeCount);
    EXPECT_EQ(nullptr, panIds);
    EXPECT_EQ(0, nShapeCount);
    SBNSearchFreeIds(panIds);

    SBNCloseDiskTree(handle);
}

}  // namespace

int main(int argc, char **argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
