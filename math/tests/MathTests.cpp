#include <EGEMath.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <type_traits>

using namespace EGE;

static_assert(sizeof(_ubool) == 4 && sizeof(Color) == 4);
static_assert(sizeof(Vector2) == 8 && sizeof(Vector3) == 12 && sizeof(Vector4) == 16);
static_assert(sizeof(Matrix2) == 16 && sizeof(Matrix3) == 36 && sizeof(Matrix4) == 64);
static_assert(sizeof(Quaternion) == 16 && std::is_trivially_copyable_v<Vector3>);

namespace {
int failures = 0;

// Keep checks active in Release, too.
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #expr); ++failures; } } while (false)

bool closeEnough(float a, float b) {
	return std::abs(a - b) < 1e-5f;
}

void transforms() {
	const float quarterTurn = Math::cPi / 2;
	CHECK(closeEnough(Vector2(3, 4).Magnitude(), 5));
	CHECK(Vector2(0, 0).Normalize() == Vector2::cXAxis);
	CHECK(Vector3(0, 0, 0).Normalize() == Vector3::cXAxis);
	CHECK(Vector3::Cross(Vector3::cXAxis, Vector3::cYAxis) == Vector3::cZAxis);
	CHECK(Vector3::Dot(Vector3(2, 3, 4), Vector3(1, -2, 3)) == 8);
	CHECK((Vector2::cXAxis * Matrix2().Rotation(quarterTurn)).Equal(Vector2::cYAxis));

	const Vector2 v(2, 3);
	const Matrix3 affine = Matrix3::CreateScaling(2, 3, 1) * Matrix3::CreateTranslation(5, 7);
	CHECK(v * affine == Vector2(9, 16));
	CHECK(affine.GetRow(2) == Vector3(5, 7, 1));
	CHECK((v * affine * Matrix3(affine).Inverse()).Equal(v));
	Transform2D t2(Vector2(5, 7), Vector2(2, 3), 0);
	CHECK(t2.ToMatrix() == affine);
	CHECK(t2 != Transform2D::cZero && Transform2D() == Transform2D::cZero);
	CHECK(Transform2D::Lerp(Transform2D::cZero, t2, 0.5f).mPosition == Vector2(2.5f, 3.5f));
	CHECK((v * t2.ToMatrix() * t2.Inverse()).Equal(v));
	CHECK((v * Camera2D(v, Vector2::cIdentity, 0).GetTransform()) == Vector2::cOrigin);

	const Quaternion rotation = Quaternion().RotationZ(quarterTurn);
	Quaternion fromEuler;
	EulerAngles(0, 0, quarterTurn).ToQuaternion(fromEuler);
	CHECK(fromEuler.Equal(rotation));
	CHECK((Vector3::cXAxis * rotation).Equal(Vector3::cYAxis));
	Matrix3 r;
	rotation.ToMatrix(r);
	const Transform3D t3(rotation, Vector3(3, 4, 5));
	const Vector3 point(1, 2, 3);
	const Matrix4 world = t3.ToMatrix();
	CHECK((point * world).Equal(Vector3(1, 5, 8)));
	CHECK((point * t3).Equal(point * world));
	CHECK((point * Matrix3x4(t3.mTranslate, r)).Equal(point * world));
	CHECK((point * t3 * Transform3D(t3).Inverse()).Equal(point, 1e-5f));
	CHECK((world * Matrix4(world).Inverse()).Equal(Matrix4::cIdentity, 1e-5f));
	CHECK((Vector4(point, 1) * world).Equal(Vector4(1, 5, 8, 1)));
	CHECK((Vector4(point, 0) * world).Equal(Vector4(-2, 1, 3, 0)));
	CHECK(Transform3D::Lerp(Transform3D::cZero, t3, 0.5f).mRotation.Equal(Quaternion().RotationZ(quarterTurn / 2)));
	CHECK((Transforms3D::cIdentity * Transforms3D(rotation, point)).mTranslate == point);
}

void projection() {
	const Vector3 eye(0, 0, 5);
	Camera camera(eye, Vector3::cOrigin, Vector3::cYAxis, 90);
	const Matrix4 view = Matrix4::CreateLookAtRH(camera.GetPosition(), camera.GetLook(), camera.GetUp());
	const Matrix4 proj = Matrix4::CreatePerspectiveFovRH(Math::Degree2Radian(camera.GetFOVDegree()), 2, 1, 11);
	CHECK(eye * view == Vector3::cOrigin);
	CHECK((Vector3(2, 1, 4) * (view * proj)).Equal(Vector3(1, 1, 0)));
	CHECK((Vector3(0, 0, -6) * view * proj).Equal(Vector3(0, 0, 1)));
	CHECK(Frustum(view, proj).Inside(Vector3::cOrigin));
	CHECK(!Frustum(view, proj).Inside(Vector3(0, 0, 6)));
	camera.Strafe(2);
	CHECK(camera.GetPosition() == Vector3(2, 0, 5));

	const Viewport screen(0, 0, 800, 400, 0, 1);
	CHECK(screen.GetAspectRatio() == 2);
	CHECK(Vector3::Convert3DTo2D(screen.GetSize(), Vector3::cOrigin) == Vector2(400, 200));
	const Ray pick = Ray::GetPickRay(400, 200, screen.GetSize(), view, proj);
	CHECK(pick.Equal(Ray(eye, -Vector3::cZAxis)));
	float d = -1;
	CHECK(Intersection::RayVSPlane(pick, Plane::cXYPlane, &d) && closeEnough(d, 5));
	CHECK(!Intersection::RayVSPlane(pick, Plane::cYZPlane));
	CHECK(Intersection::RayVSAABox(pick, Bounds(-1, -1, -1, 1, 1, 1), &d) && closeEnough(d, 4));
	const Vector3 points[] = {{-2, -1, 0}, {2, -1, 0}, {0, 1, 0}};
	_byte bytes[sizeof(points) + 1];
	std::memcpy(bytes + 1, points, sizeof(points));
	const _word indices[] = {0, 1, 2, 0, 1, 3};
	CHECK(Intersection::RayVSMesh(pick, sizeof(Vector3), 3, bytes + 1, 6, indices, &d) && closeEnough(d, 5));
	CHECK(!Intersection::RayVSMesh(pick, sizeof(Vector3), 2, bytes + 1, 0, nullptr));
}

void geometry() {
	const Box box(-2, -1, -1, 2, 1, 1);
	const Box rotated = box * Matrix4().RotationZ(Math::cPi / 2);
	CHECK(Intersection::BoxVSBox(box, rotated));
	CHECK(!Intersection::BoxVSBox(box, rotated * Matrix4().Translation(8, 0, 0)));
	CHECK(Intersection::SphereVSBox(Sphere(Vector3(0, 2, 0), 0.25f), rotated));
	CHECK(!Intersection::SphereVSBox(Sphere(Vector3(2, 0, 0), 0.25f), rotated));
	CHECK(Intersection::AABoxVSSphere(Bounds(-1, -1, -1, 1, 1, 1), Sphere(Vector3::cOrigin, 2)));
	CHECK(Intersection::OBBoxVSOBBox(ColliderBox2D({0, 0}, 2, 2, 0), ColliderBox2D({1, 1}, 2, 2, 0.5f)));
	CHECK(ColliderBox2D::cNull.mAxis[0] == Vector2::cOrigin);
	CHECK(ColliderBox2D(Vector2(0, 0), 0, 1, 0).mAxis[0] == Vector2::cOrigin);
	Vector2 crossing;
	CHECK(Intersection::Line2DVsLine2D(Line2D({0, 0}, {2, 2}), Line2D({0, 2}, {2, 0}), &crossing));
	CHECK(crossing == Vector2(1, 1));
	Vector2Array square{{0, 0}, {0, 2}, {2, 2}, {2, 0}};
	Polygon2D polygon(square);
	CHECK(polygon.IsPointIn(crossing));
	Triangle2DArray tris;
	polygon.ToTriangleArray(tris);
	CHECK(tris.Number() == 2 && tris[0].GetArea() + tris[1].GetArea() == 4);
	CHECK(!Intersection::Polygon2DVSPolygon2D(nullptr, 0, square.GetBuffer(), 4, crossing).mIntersect);
	CHECK(Intersection::Polygon2DVSPolygon2D(square.GetBuffer(), 4, square.GetBuffer(), 4, crossing).mIntersect);
	CHECK(!Polygon2D::GetCircleProgressPolygon({30, 30}, {5, 5}, FloatRange(0, Math::cPi / 2), polygon));
	CHECK((RectF::Intersect(RectF(0, 0, 5, 5), RectF(3, 3, 7, 7)) == RectF(3, 3, 5, 5)));
	CHECK(PointF::cZeroPoint == PointF(0.0000001f, 0));
	CHECK(Ratio(800, 400).UpdateSize(400.0f, 400.0f) == Vector2(400, 200));
}

void interpolation() {
	struct Curve { float (*value)(float); float (*integral)(); };
#define CURVE(name) {Interpolation::name, Interpolation::Integral##name}
#define FAMILY(name) CURVE(name##In), CURVE(name##Out), CURVE(name##InOut), CURVE(name##OutIn)
	constexpr Curve curves[] = {
		CURVE(Current), CURVE(Next), CURVE(Middle), CURVE(Linear),
		FAMILY(Sine), FAMILY(Quad), FAMILY(Cubic), CURVE(InQuartIn), CURVE(InQuartOut),
		FAMILY(Quart), FAMILY(Quint), FAMILY(Expo), FAMILY(Circ), CURVE(Elastic),
		FAMILY(Elastic), FAMILY(Back), FAMILY(Bounce)
	};
#undef FAMILY
#undef CURVE
	static_assert(std::size(curves) == 47);
	for (const auto& curve : curves) {
		CHECK(std::isfinite(curve.integral()));
		for (float t : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) CHECK(std::isfinite(curve.value(t)));
	}
	CHECK(closeEnough(Interpolation::QuadIn(0.5f), 0.25f));
	CHECK(closeEnough(Interpolation::IntegralLinear(), 0.5f));
	CHECK(static_cast<_dword>(Color::cRed) == 0xffff0000u);
	CHECK(static_cast<_dword>(Color::Lerp(Color::cRed, Color::cBlue, 0.5f)) == 0xff7f007fu);
	CHECK(closeEnough(Color(0x80ff8020u).Alpha(), 128.0f / 255));
	CHECK(Math::IsPrime(4294967291u) && !Math::IsPrime(9));
	CHECK(!Math::IsPowerOf2(0) && Math::IsPowerOf2(1024));
	CHECK(Math::UpperBoundPowerOf2(0xffffffffu) == 0);
	CHECK(Math::LowerBoundPowerOf2(0xffffffffu) == 0x80000000u);
	CHECK(Math::LowerBoundPowerOf2(16) == 8 && Math::UpperBoundPowerOf2(16) == 16);
	CHECK(Math::BSwapFloat(Math::BSwapFloat(1.25f)) == 1.25f);
	CHECK(Ray(1, 2, 3, 0, 1, 0).Equal(Ray(1.1f, 2, 3, 0, 1, 0), 0.2f));
	LCGRandom random;
	CHECK(random.Gen() == 12345u);
}
} // namespace

int main() {
	transforms();
	projection();
	geometry();
	interpolation();
	return failures == 0 ? 0 : 1;
}
