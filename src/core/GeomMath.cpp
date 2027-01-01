/*
 * Stellarium
 * Copyright (C) 2011-2012 Andrei Borza (from Scenery3d plug-in)
 * Copyright (C) 2016 Florian Schaukowitsch
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Suite 500, Boston, MA  02110-1335, USA.
 */

#include "GeomMath.hpp"

#include <algorithm>

int unoccludedUnitSphereSegments(const Vec3d& observer, const Vec3d& start, const Vec3d& end,
                                 std::array<Vec2d, 5>& intervals, bool onlyInFront)
{
	const Vec3d delta = end - start;
	const Vec3d ray = start - observer;
	const Vec3d crossStart = observer ^ start;
	const Vec3d crossDelta = observer ^ delta;
	std::array<double, 6> boundaries = {{0., 1., 0., 0., 0., 0.}};
	int count = 2;
	const auto addRoots = [&boundaries, &count](double a, double b, double c)
	{
		const auto add = [&boundaries, &count](double t)
		{
			if (t > 0. && t < 1.)
				boundaries[count++] = t;
		};
		if (a == 0.)
		{
			if (b != 0.)
				add(-c / b);
			return;
		}
		const double discriminant = b*b - 4.*a*c;
		if (discriminant <= 0.)
			return;
		const double q = -0.5 * (b + std::copysign(std::sqrt(discriminant), b));
		add(q / a);
		add(c / q);
	};

	// Boundaries occur where the observer's ray is tangent to the sphere or
	// where the segment itself crosses the sphere.
	addRoots(delta.normSquared() - crossDelta.normSquared(),
	         2.*(ray.dot(delta) - crossStart.dot(crossDelta)),
	         ray.normSquared() - crossStart.normSquared());
	addRoots(delta.normSquared(), 2.*start.dot(delta), start.normSquared() - 1.);
	std::sort(boundaries.begin(), boundaries.begin() + count);

	int visibleCount = 0;
	for (int i = 0; i + 1 < count; ++i)
	{
		const double lo = boundaries[i];
		const double hi = boundaries[i+1];
		if (hi <= lo)
			continue;
		const Vec3d direction = start + delta * ((lo + hi) * 0.5) - observer;
		const double lengthSquared = direction.normSquared();
		const double t = lengthSquared > 0. ? std::max(0., std::min(1., -observer.dot(direction) / lengthSquared)) : 0.;
		bool keep = (observer + direction * t).normSquared() >= 1.;
		if (keep && onlyInFront)
		{
			// The line of sight, extended beyond the point, must hit the sphere.
			const double beyond = lengthSquared > 0. ? std::max(0., -observer.dot(direction) / lengthSquared) : 0.;
			keep = (observer + direction * beyond).normSquared() < 1.;
		}
		if (keep)
		{
			if (visibleCount > 0 && intervals[visibleCount-1][1] == lo)
				intervals[visibleCount-1][1] = hi;
			else
				intervals[visibleCount++] = Vec2d(lo, hi);
		}
	}
	return visibleCount;
}

namespace
{
// Möller–Trumbore test of the ray origin + t*direction, 0 < t < maxT, against all triangles.
bool rayHitsMesh(const Vec3d& origin, const Vec3d& direction, double maxT,
                 const QVector<Vec3f>& vertices, const QVector<unsigned int>& indices, double vertexScale)
{
	constexpr double tolerance = 1e-9; // don't let rays slip through shared edges
	for (int i = 0; i + 2 < indices.size(); i += 3)
	{
		const Vec3d v0 = vertices[indices[i]].toVec3d() * vertexScale;
		const Vec3d edge1 = vertices[indices[i+1]].toVec3d() * vertexScale - v0;
		const Vec3d edge2 = vertices[indices[i+2]].toVec3d() * vertexScale - v0;
		const Vec3d p = direction ^ edge2;
		const double det = edge1.dot(p);
		if (std::abs(det) < 1e-15)
			continue;
		const Vec3d fromV0 = origin - v0;
		const double u = fromV0.dot(p) / det;
		if (u < -tolerance || u > 1. + tolerance)
			continue;
		const Vec3d q = fromV0 ^ edge1;
		const double v = direction.dot(q) / det;
		if (v < -tolerance || u + v > 1. + tolerance)
			continue;
		const double t = edge2.dot(q) / det;
		if (t > tolerance && t < maxT)
			return true;
	}
	return false;
}
}

void unoccludedMeshSegments(const Vec3d& observer, const Vec3d& start, const Vec3d& end,
                            const QVector<Vec3f>& vertices, const QVector<unsigned int>& indices,
                            double vertexScale, QVarLengthArray<Vec2d, 8>& intervals, bool onlyInFront)
{
	intervals.clear();
	const auto append = [&intervals](double lo, double hi)
	{
		if (hi <= lo)
			return;
		if (!intervals.isEmpty() && intervals.last()[1] >= lo)
			intervals.last()[1] = hi;
		else
			intervals.append(Vec2d(lo, hi));
	};
	const Vec3d delta = end - start;
	const auto isVisible = [&](double s)
	{
		const Vec3d point = start + delta * s;
		Vec3d toObserver = observer - point;
		const double distance = toObserver.norm();
		if (distance <= 0.)
			return true;
		toObserver /= distance;
		if (rayHitsMesh(point, toObserver, distance, vertices, indices, vertexScale))
			return false;
		return !onlyInFront || rayHitsMesh(point, -toObserver, std::numeric_limits<double>::max(),
		                                   vertices, indices, vertexScale);
	};
	// Only the parts which the bounding sphere hides need testing against the mesh.
	const auto sample = [&](double from, double to)
	{
		if (to <= from)
			return;
		constexpr int steps = 32;
		double previous = from;
		bool previousVisible = isVisible(from);
		double visibleFrom = from;
		for (int i = 1; i <= steps; ++i)
		{
			const double s = i == steps ? to : from + (to - from) * i / steps;
			const bool visible = isVisible(s);
			if (visible != previousVisible)
			{
				double lo = previous;
				double hi = s;
				for (int n = 0; n < 10; ++n)
				{
					const double mid = (lo + hi) * 0.5;
					(isVisible(mid) == previousVisible ? lo : hi) = mid;
				}
				const double boundary = (lo + hi) * 0.5;
				if (visible)
					visibleFrom = boundary;
				else
					append(visibleFrom, boundary);
			}
			previous = s;
			previousVisible = visible;
		}
		if (previousVisible)
			append(visibleFrom, to);
	};

	std::array<Vec2d, 5> clear;
	const int count = unoccludedUnitSphereSegments(observer, start, end, clear);
	QVarLengthArray<Vec2d, 10> candidates;
	double covered = 0.;
	for (int i = 0; i < count; ++i)
	{
		candidates.append(Vec2d(covered, clear[i][0]));
		covered = clear[i][1];
	}
	candidates.append(Vec2d(covered, 1.));
	if (onlyInFront)
	{
		// Parts in front of the bounding sphere may still overlap the mesh.
		std::array<Vec2d, 5> front;
		const int frontCount = unoccludedUnitSphereSegments(observer, start, end, front, true);
		for (int i = 0; i < frontCount; ++i)
			candidates.append(front[i]);
		std::sort(candidates.begin(), candidates.end(),
		          [](const Vec2d& a, const Vec2d& b) { return a[0] < b[0]; });
		for (const Vec2d& candidate : std::as_const(candidates))
			sample(candidate[0], candidate[1]);
		return;
	}
	for (int i = 0; i < candidates.size(); ++i)
	{
		sample(candidates[i][0], candidates[i][1]);
		if (i < count)
			append(clear[i][0], clear[i][1]);
	}
}

AABBox::AABBox()
{
	*this = AABBox(Vec3f(std::numeric_limits<float>::infinity()),Vec3f(-std::numeric_limits<float>::infinity()));
}

AABBox::AABBox(const Vec3f& min, const Vec3f& max): min(min), max(max)
{
}

void AABBox::expand(const Vec3f &vec)
{
	min = Vec3f(	std::min(vec.v[0], min.v[0]),
			std::min(vec.v[1], min.v[1]),
			std::min(vec.v[2], min.v[2]));
	max = Vec3f(	std::max(vec.v[0], max.v[0]),
			std::max(vec.v[1], max.v[1]),
			std::max(vec.v[2], max.v[2]));
}

void AABBox::expand(const AABBox &box)
{
	expand(box.min);
	expand(box.max);
}

void AABBox::reset()
{
	//! use the constructor to avoid duplication
	*this = AABBox();
}

bool AABBox::isValid() const
{
	return (	min[0] < max[0] &&
			min[1] < max[1] &&
			min[2] < max[2]);
}

float AABBox::getVolume() const
{
	Vec3f diff = max - min;
	return diff[0]*diff[1]*diff[2];
}

Vec3f AABBox::getCorner(AABBox::Corner corner) const
{
	switch(corner)
	{
		case MinMinMin:
			return min;
		case MaxMinMin:
			return Vec3f(max.v[0], min.v[1], min.v[2]);
		case MaxMaxMin:
			return Vec3f(max.v[0], max.v[1], min.v[2]);
		case MinMaxMin:
			return Vec3f(min.v[0], max.v[1], min.v[2]);
		case MinMinMax:
			return Vec3f(min.v[0], min.v[1], max.v[2]);
		case MaxMinMax:
			return Vec3f(max.v[0], min.v[1], max.v[2]);
		case MaxMaxMax:
			return max;
		case MinMaxMax:
			return Vec3f(min.v[0], max.v[1], max.v[2]);
		default:
			//! Invalid case
			//! use a sNaN to detect bugs
			return Vec3f(std::numeric_limits<float>::signaling_NaN());
	}
}

Vec4f AABBox::getPlane(AABBox::Face p) const
{
	switch(p)
	{
		case Front:
			return Vec4f(0.0f, -1.0f, 0.0f, -min.v[1]);
		case Back:
			return Vec4f(0.0f, 1.0f, 0.0f, max.v[1]);
		case Bottom:
			return Vec4f(0.0f, 0.0f, -1.0f, -min.v[2]);
		case Top:
			return Vec4f(0.0f, 0.0f, 1.0f, max.v[2]);
		case Left:
			return Vec4f(-1.0f, 0.0f, 0.0f, -min.v[0]);
		case Right:
			return Vec4f(1.0f, 0.0f, 0.0f, max.v[0]);
		default:
			//! Invalid case
			//! use a sNaN to detect bugs
			return Vec4f(std::numeric_limits<float>::signaling_NaN());
	}
}

Vec3f AABBox::positiveVertex(Vec3f& normal) const
{
	Vec3f out = min;

	if(normal.v[0] >= 0.0f)
		out.v[0] = max.v[0];
	if(normal.v[1] >= 0.0f)
		out.v[1] = max.v[1];
	if(normal.v[2] >= 0.0f)
		out.v[2] = max.v[2];

	return out;
}

Vec3f AABBox::negativeVertex(Vec3f& normal) const
{
	Vec3f out = max;

	if(normal.v[0] >= 0.0f)
		out.v[0] = min.v[0];
	if(normal.v[1] >= 0.0f)
		out.v[1] = min.v[1];
	if(normal.v[2] >= 0.0f)
		out.v[2] = min.v[2];

	return out;
}

Line::Line(const Vec3f &p, const Vec3f &dir): startPoint(p), direction(dir)
{
	endPoint = startPoint + direction;
}

Vec3f Line::getPoint(float val) const
{
	return startPoint + (val*direction);
}
