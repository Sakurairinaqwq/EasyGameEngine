#include <EGEMath.h>

using namespace EGE;

const Transforms3D Transforms3D::cIdentity(Quaternion(0, 0, 0, 1), Vector3(0, 0, 0));

//----------------------------------------------------------------------------
// Transforms3D Implementation
//----------------------------------------------------------------------------

Transforms3D& Transforms3D::operator *= ( const Transforms3D& transform )
{
	mRotation *= transform.mRotation;
	mTranslate *= transform.mRotation;
	mTranslate += transform.mTranslate;
	return *this;
}

Transforms3D Transforms3D::operator * ( const Transforms3D& transform ) const
{
	Transforms3D returntransform( *this );
	return returntransform *= transform;
}
