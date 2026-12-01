#ifndef D06DCD41_39DE_4E65_BE65_02337BB19A39
#define D06DCD41_39DE_4E65_BE65_02337BB19A39

// 09/13/26, 05:07 <PQCraft>    oh btw, @untodesu lemme know if you if you have a specific
//                              need to take an index, turn it into a random looking id,
//                              and turn that id back into an index
// 09/13/26, 05:10 <PQCraft>    i needed it for the build system so i whipped this up
// 09/13/26, 13:34 <untodesu>   what the fuck
// 09/13/26, 13:34 <untodesu>   dark magic
// 09/13/26, 13:34 <untodesu>   just xor the fucker no?
// 09/13/26, 21:51 <PQCraft>    nah because just xor wouldn't make it look random
// 09/13/26, 21:51 <PQCraft>    [image]
// 09/13/26, 21:52 <PQCraft>    they all look pretty random and are guaranteed to be unique
// 09/13/26, 21:52 <PQCraft>    which is why you can turn them back into the number they came from
// 09/13/26, 21:52 <PQCraft>    btw the top half of the demo output just runs through 0 to 31, and
//                              the second half runs through 32 numbers with a random starting point
// 09/14/26, 11:40 <untodesu>   I see
// 09/14/26, 11:40 <untodesu>   Might use it for stuff
// 09/14/26, 11:41 <PQCraft>    gist link for the version with a few useful comments
//                              https://gist.github.com/PQCraft/e9803168d17488d512a39f3b16d1156d
// 09/14/26, 11:42 <untodesu>   if I add it imma have a co-authored thing linking to you

class FakeRand final {
public:
    constexpr explicit FakeRand(std::uint64_t mul, std::uint64_t add);
    constexpr std::uint64_t get(std::uint64_t index) const;
    constexpr std::uint64_t rev(std::uint64_t value) const;

private:
    std::uint64_t m_add;
    std::uint64_t m_mul;
    std::uint64_t m_inv_mul;
};

constexpr FakeRand::FakeRand(std::uint64_t mul, std::uint64_t add)
{
    m_add = add;
    m_mul = mul | UINT64_C(1); // must be odd

    m_inv_mul = m_mul;                            // 1
    m_inv_mul *= UINT64_C(2) - m_mul * m_inv_mul; // 2
    m_inv_mul *= UINT64_C(2) - m_mul * m_inv_mul; // 4
    m_inv_mul *= UINT64_C(2) - m_mul * m_inv_mul; // 8
    m_inv_mul *= UINT64_C(2) - m_mul * m_inv_mul; // 16
    m_inv_mul *= UINT64_C(2) - m_mul * m_inv_mul; // 32
    m_inv_mul *= UINT64_C(2) - m_mul * m_inv_mul; // 64
}

constexpr std::uint64_t FakeRand::get(std::uint64_t index) const
{
    return (index * m_mul + m_add) ^ UINT64_C(0x5555555555555555);
}

constexpr std::uint64_t FakeRand::rev(std::uint64_t value) const
{
    return ((value ^ UINT64_C(0x5555555555555555)) - m_add) * m_inv_mul;
}

#endif /* D06DCD41_39DE_4E65_BE65_02337BB19A39 */
