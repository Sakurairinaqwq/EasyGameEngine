#include <EGEMath.h>

namespace EGE {

template <>
const PointI PointI::cZeroPoint(0, 0);
template <>
const PointI PointI::cMaxPoint(0x7FFFFFFF, 0x7FFFFFFF);
template <>
const PointI PointI::cMinPoint(-2147483647, -2147483647);

template <>
const PointU PointU::cZeroPoint(0, 0);
template <>
const PointU PointU::cMaxPoint(0xFFFFFFFF, 0xFFFFFFFF);
template <>
const PointU PointU::cMinPoint(0x00000001, 0x00000001);

template <>
const PointF PointF::cZeroPoint(0.0f, 0.0f);
template <>
const PointF PointF::cMaxPoint(3.402823466e+38f, 3.402823466e+38f);
template <>
const PointF PointF::cMinPoint(-3.402823466e+38f, -3.402823466e+38f);

template <>
const RectI RectI::cNull(0, 0, 0, 0);
template <>
const RectU RectU::cNull(0, 0, 0, 0);
template <>
const RectF RectF::cNull(0.0f, 0.0f, 0.0f, 0.0f);

template <>
const RectI RectI::cMax(Math::cMinInt, Math::cMinInt, Math::cMaxInt, Math::cMaxInt);
template <>
const RectU RectU::cMax(Math::cMinDword, Math::cMinDword, Math::cMaxDword, Math::cMaxDword);
template <>
const RectF RectF::cMax(Math::cMinFloat, Math::cMinFloat, Math::cMaxFloat, Math::cMaxFloat);

template <>
const WordRange WordRange::cNull(0, 0);
template <>
const DwordRange DwordRange::cNull(0, 0);
template <>
const QwordRange QwordRange::cNull(0, 0);
template <>
const FloatRange FloatRange::cNull(0.0f, 0.0f);
template <>
const IntRange IntRange::cNull(0, 0);
template <>
const ShortRange ShortRange::cNull(0, 0);

} // namespace EGE
