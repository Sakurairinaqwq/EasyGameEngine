#pragma once

// Standalone math subset of zopenge/EasyGameEngine (MIT, see ../LICENSE).
// Include this header, not the individual, mutually dependent class headers.
#include <bit>
#include <cassert>
#include <cmath>
#include <iterator>

#include "EGEMath/Types.h"
#include "EGEMath/Mathics.h"
#include "EGEMath/Interpolation.h"
#include "EGEMath/Array.h"
#include "EGEMath/Point.h"
#include "EGEMath/Rect.h"
#include "EGEMath/Range.h"

namespace EGE {
using PointI = Point<_int>;
using PointU = Point<_dword>;
using PointF = Point<_float>;
using RectI = Rect<_int>;
using RectU = Rect<_dword>;
using RectF = Rect<_float>;
using ShortRange = Range<_short>;
using IntRange = Range<_int>;
using WordRange = Range<_word>;
using DwordRange = Range<_dword>;
using QwordRange = Range<_qword>;
using FloatRange = Range<_float>;

template <>
inline _ubool PointF::operator==(const PointF& point) const {
	return Math::Equal(x, point.x) && Math::Equal(y, point.y);
}

template <>
inline _ubool PointF::operator!=(const PointF& point) const {
	return !(*this == point);
}

template <>
inline _ubool RectF::operator==(const RectF& rect) const {
	return Math::Equal(l, rect.l) && Math::Equal(t, rect.t) && Math::Equal(r, rect.r) && Math::Equal(b, rect.b);
}

template <>
inline _ubool RectF::operator!=(const RectF& rect) const {
	return !(*this == rect);
}
} // namespace EGE

#include "EGEMath/Vector2.h"
#include "EGEMath/Vector3.h"
#include "EGEMath/Vector4.h"
#include "EGEMath/EulerAngles.h"
#include "EGEMath/Quaternion.h"
#include "EGEMath/Matrix2.h"
#include "EGEMath/Matrix3.h"
#include "EGEMath/Matrix3x4.h"
#include "EGEMath/Matrix4.h"
#include "EGEMath/Transform2D.h"
#include "EGEMath/Transform3D.h"
#include "EGEMath/Transforms3D.h"
#include "EGEMath/Line.h"

namespace EGE {
using Line2D = Line<Vector2>;
using Line3D = Line<Vector3>;
} // namespace EGE

#include "EGEMath/Box.h"
#include "EGEMath/ColliderBox2D.h"
#include "EGEMath/Plane.h"
#include "EGEMath/Ray.h"
#include "EGEMath/Sphere.h"
#include "EGEMath/Triangle.h"
#include "EGEMath/Triangle2D.h"
#include "EGEMath/Polygon2D.h"
#include "EGEMath/Viewport.h"
#include "EGEMath/Bounds.h"
#include "EGEMath/Frustum.h"
#include "EGEMath/Camera.h"
#include "EGEMath/Camera2D.h"
#include "EGEMath/Color.h"
#include "EGEMath/Intersection.h"
#include "EGEMath/Random.h"
#include "EGEMath/Ratio.h"

namespace EGE {
using Line2DArray = Array<Line2D>;
using Line3DArray = Array<Line3D>;
using ColorArray = Array<Color>;
using Vector2Array = Array<Vector2>;
using Vector3Array = Array<Vector3>;
using Matrix2Array = Array<Matrix2>;
using Matrix3Array = Array<Matrix3>;
using Matrix3x4Array = Array<Matrix3x4>;
using Matrix4Array = Array<Matrix4>;
using TriangleArray = Array<Triangle>;
using Triangle2DArray = Array<Triangle2D>;
} // namespace EGE
