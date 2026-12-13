/*
 * Stellarium
 * Copyright (C) 2009 Fabien Chereau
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

#ifndef STELSPHERICALINDEX_HPP
#define STELSPHERICALINDEX_HPP

#include "StelRegionObject.hpp"

#include <limits>

//! @class StelSphericalIndex
//! Container allowing to store and query SphericalRegion.
class StelSphericalIndex
{
public:
	StelSphericalIndex(int maxObjectsPerNode = 100, int maxLevel=7);
	virtual ~StelSphericalIndex();

	//! Insert the given object in the StelSphericalIndex.
	//! @param threshold an optional filtering threshold: the overloads taking a maxThreshold only process
	//! the elements whose threshold is <= maxThreshold, and skip whole subtrees above it without visiting them.
	void insert(StelRegionObjectP obj, float threshold=0.f);

	//! Recompute the threshold of every element as thresholdFunc(const StelRegionObject*).
	//! The tree structure, and hence the processing order, is left unchanged.
	template<class ThresholdFunc> void updateThresholds(const ThresholdFunc& thresholdFunc)
	{
		rootNode->updateThresholds(thresholdFunc);
	}

	//! Process all the objects intersecting the given region using the passed function object.
	template<class FuncObject> void processIntersectingRegions(const SphericalRegion* region, FuncObject& func) const
	{
		rootNode->processIntersectingRegions(region, func);
	}

	//! Process all the objects intersecting the given region using the passed function object.
	template<class FuncObject> void processIntersectingPointInRegions(const SphericalRegion* region, FuncObject& func) const
	{
		rootNode->processIntersectingPointInRegions(region, func);
	}

	//! Same as processIntersectingPointInRegions(), but only for the objects whose threshold is <= maxThreshold.
	//! Subtrees in which all thresholds are above maxThreshold are not visited at all. The remaining objects are
	//! processed in the same order as by processIntersectingPointInRegions().
	template<class FuncObject> void processIntersectingPointInRegions(const SphericalRegion* region, float maxThreshold, FuncObject& func) const
	{
		rootNode->processIntersectingPointInRegions(region, maxThreshold, func);
	}
	
	//! Process all the objects intersecting the given region using the passed function object.
	template<class FuncObject> void processBoundingCapIntersectingRegions(const SphericalCap& cap, FuncObject& func) const
	{
		rootNode->processBoundingCapIntersectingRegions(cap, func);
	}
	
	//! Process all the objects contained in the given region using the passed function object.
	template<class FuncObject> void processContainedRegions(const SphericalRegion* region, FuncObject& func) const
	{
		rootNode->processContainedRegions(region, func);
	}

	//! Process all the objects intersecting the given region using the passed function object.
	template<class FuncObject> void processAll(FuncObject& func) const
	{
		rootNode->processAll(func);
	}

	//! Remove all the elements in the container.
	void clear()
	{
		rootNode->clear();
	}

	//! Return the total number of elements in the container.
	unsigned int count()
	{
		CountFunc func;
		processAll<CountFunc>(func);
		return func.nb;
	}

private:
	struct CountFunc
	{
		CountFunc() : nb(0) {;}
		void operator()(const StelRegionObject*)
		{
			++nb;
		}
		unsigned int nb;
	};

	//! The elements stored in the container.
	struct NodeElem
	{
		NodeElem() {;}
		NodeElem(StelRegionObjectP aobj, float athreshold=0.f) : obj(aobj), cap(obj->getRegion()->getBoundingCap()), threshold(athreshold) {;}
		StelRegionObjectP obj;
		SphericalCap cap;
		float threshold = 0.f;
	};

	//! @class Node
	//! The base node class. Final nodes contain a list of NodeElem, other
	//! nodes link to child nodes subdivising it spatially.
	struct Node
	{
		virtual ~Node() {;}
		QVector<NodeElem> elements;
		QVector<Node> children;
		SphericalConvexPolygon triangle;
		//! The smallest threshold of all the elements in this node and its children.
		float minThreshold = std::numeric_limits<float>::max();
		//! Split each triangles in to 4 subtriangles.
		virtual void split()
		{
			// Default implementation for HTM triangle more than level 0
			Q_ASSERT(children.empty());
			Q_ASSERT(triangle.getConvexContour().size() == 3);

			const Vec3d& c0 = triangle.getConvexContour().at(0);
			const Vec3d& c1 = triangle.getConvexContour().at(1);
			const Vec3d& c2 = triangle.getConvexContour().at(2);

			Q_ASSERT((c1^c0)*c2 >= 0.0);
			Vec3d e0(c1[0]+c2[0], c1[1]+c2[1], c1[2]+c2[2]);
			e0.normalize();
			Vec3d e1(c2[0]+c0[0], c2[1]+c0[1], c2[2]+c0[2]);
			e1.normalize();
			Vec3d e2(c0[0]+c1[0], c0[1]+c1[1], c0[2]+c1[2]);
			e2.normalize();

			children.resize(4);
			children[0].triangle = SphericalConvexPolygon(e1,c0,e2);
			Q_ASSERT(children[0].triangle.checkValid());
			children[1].triangle = SphericalConvexPolygon(e0,e2,c1);
			Q_ASSERT(children[1].triangle.checkValid());
			children[2].triangle = SphericalConvexPolygon(c2,e1,e0);
			Q_ASSERT(children[2].triangle.checkValid());
			children[3].triangle = SphericalConvexPolygon(e2,e0,e1);
			Q_ASSERT(children[3].triangle.checkValid());
		}

		//! Suppress everything
		void clear()
		{
			elements.clear();
			children.clear();
			minThreshold = std::numeric_limits<float>::max();
		}
	};

	//! @class RootNode
	//! The first Node of a tree. It has a special subdivision of the sphere in an octahedron.
	class RootNode : public Node
	{
		public:
			RootNode(int amaxObjectsPerNode, int amaxLevel) : maxObjectsPerNode(amaxObjectsPerNode), maxLevel(amaxLevel)
			{
			}

			virtual ~RootNode() {}
			
			//! Create the 8 triangles of the octahedron.
			virtual void split()
			{
				static const Vec3d vertice[6] =
				{
					Vec3d(0,0,1), Vec3d(1,0,0), Vec3d(0,1,0), Vec3d(-1,0,0), Vec3d(0,-1,0), Vec3d(0,0,-1)
				};

				static const int verticeIndice[8][3] =
				{
					{0,2,1}, {0,1,4}, {0,4,3}, {0,3,2}, {5,1,2}, {5,4,1}, {5,3,4}, {5,2,3}
				};

				// Create the 8 base triangles
				Node node;
				for (int i=0;i<8;++i)
				{
					node.triangle = SphericalConvexPolygon(vertice[verticeIndice[i][0]], vertice[verticeIndice[i][1]], vertice[verticeIndice[i][2]]);
					Q_ASSERT(node.triangle.checkValid());
					children.append(node);
				}
			}

			//! Insert the given element in the StelSphericalIndex.
			void insert(const NodeElem& el, int level)
			{
				insert(*this, el, level);
			}

			//! Process all the objects intersecting the given region using the passed function object.
			template<class FuncObject> void processIntersectingRegions(const SphericalRegion* region, FuncObject& func) const
			{
				processIntersectingRegions(*this, region, func);
			}
			
			//! Process all the objects intersecting the given region using the passed function object.
			template<class FuncObject> void processIntersectingPointInRegions(const SphericalRegion* region, FuncObject& func) const
			{
				processIntersectingPointInRegions(*this, region, func);
			}

			template<class FuncObject> void processIntersectingPointInRegions(const SphericalRegion* region, float maxThreshold, FuncObject& func) const
			{
				processIntersectingPointInRegions(*this, region, maxThreshold, func);
			}

			template<class ThresholdFunc> void updateThresholds(const ThresholdFunc& thresholdFunc)
			{
				updateThresholds(*this, thresholdFunc);
			}
			
			template<class FuncObject> void processBoundingCapIntersectingRegions(const SphericalCap& cap, FuncObject& func) const
			{
				processBoundingCapIntersectingRegions(*this, cap, func);
			}

			//! Process all the objects contained the given region using the passed function object.
			template<class FuncObject> void processContainedRegions(const SphericalRegion* region, FuncObject& func) const
			{
				processContainedRegions(*this, region, func);
			}

			//! Process all the objects intersecting the given region using the passed function object.
			template<class FuncObject> void processAll(FuncObject& func) const
			{
				processAll(*this, func);
			}

		private:
			//! Insert the given element in the given node.
			void insert(Node& node, const NodeElem& el, int level)
			{
				node.minThreshold = qMin(node.minThreshold, el.threshold);
				if (node.children.isEmpty())
				{
					node.elements.append(el);
					// If we have too many objects in the node, we split it.
					if (level<maxLevel && node.elements.size() > maxObjectsPerNode)
					{
						node.split();
						const QVector<NodeElem> nodeElems = node.elements;
						node.elements.clear();
						// Re-insert the elements
						for (QVector<NodeElem>::ConstIterator iter = nodeElems.constBegin();iter != nodeElems.constEnd(); ++iter)
						{
							insert(node, *iter, level);
						}
					}
					return;
				}

				// If we have children and one of them contains the element, store it in a sub-level
				for (auto& child : node.children)
				{
					if (((SphericalRegion*)&(child.triangle))->contains(el.obj->getRegion().data()))
					{
						insert(child, el, level + 1);
						return;
					}
				}
				// Else store it here
				node.elements.append(el);
			}

			//! Process all the objects intersecting the given region using the passed function object.
			template<class FuncObject> void processIntersectingRegions(const Node& node, const SphericalRegion* region, FuncObject& func) const
			{
				for (const auto& el : node.elements)
				{
					if (region->intersects(el.obj->getRegion().data()))
						func(&(*el.obj));
				}
				for (const auto& child : node.children)
				{
					if (region->contains(child.triangle))
						processAll(child, func);
					else if (region->intersects(child.triangle))
						processIntersectingRegions(child, region, func);
				}
			}
			
			//! Process all the objects with point intersecting the given region using the passed function object.
			template<class FuncObject> void processIntersectingPointInRegions(const Node& node, const SphericalRegion* region, FuncObject& func) const
			{
				for (const auto& el : node.elements)
				{
					if (region->contains(el.obj->getPointInRegion()))
						func(&(*el.obj));
				}
				for (const auto& child : node.children)
				{
					if (region->contains(child.triangle))
						processAll(child, func);
					else if (region->intersects(child.triangle))
						processIntersectingPointInRegions(child, region, func);
				}
			}
			
			//! Process the objects with point intersecting the given region and threshold <= maxThreshold.
			template<class FuncObject> void processIntersectingPointInRegions(const Node& node, const SphericalRegion* region, float maxThreshold, FuncObject& func) const
			{
				for (const auto& el : node.elements)
				{
					if (el.threshold <= maxThreshold && region->contains(el.obj->getPointInRegion()))
						func(&(*el.obj));
				}
				for (const auto& child : node.children)
				{
					if (child.minThreshold > maxThreshold)
						continue;
					if (region->contains(child.triangle))
						processAll(child, maxThreshold, func);
					else if (region->intersects(child.triangle))
						processIntersectingPointInRegions(child, region, maxThreshold, func);
				}
			}

			//! Process all the objects with threshold <= maxThreshold.
			template<class FuncObject> void processAll(const Node& node, float maxThreshold, FuncObject& func) const
			{
				for (const auto& el : node.elements)
				{
					if (el.threshold <= maxThreshold)
						func(&(*el.obj));
				}
				for (const auto& child : node.children)
				{
					if (child.minThreshold <= maxThreshold)
						processAll(child, maxThreshold, func);
				}
			}

			//! Recompute the thresholds of all the elements and the minimum thresholds of the nodes.
			template<class ThresholdFunc> void updateThresholds(Node& node, const ThresholdFunc& thresholdFunc)
			{
				node.minThreshold = std::numeric_limits<float>::max();
				for (auto& el : node.elements)
				{
					el.threshold = thresholdFunc(&(*el.obj));
					node.minThreshold = qMin(node.minThreshold, el.threshold);
				}
				for (auto& child : node.children)
				{
					updateThresholds(child, thresholdFunc);
					node.minThreshold = qMin(node.minThreshold, child.minThreshold);
				}
			}

			template<class FuncObject> void processBoundingCapIntersectingRegions(const Node& node, const SphericalCap& cap, FuncObject& func) const
			{
				for (const auto& el : node.elements)
				{
					if (cap.intersects(el.cap))
						func(&(*el.obj));
				}
				for (const auto& child : node.children)
				{
					if (cap.contains(child.triangle))
						processAll(child, func);
					else if (cap.intersects(child.triangle))
						processBoundingCapIntersectingRegions(child, cap, func);
				}
			}

			//! Process all the objects contained the given region using the passed function object.
			template<class FuncObject> void processContainedRegions(const Node& node, const SphericalRegion* region, FuncObject& func) const
			{
				for (const auto& el : node.elements)
				{
					if (region->contains(el.obj->getRegion().data()))
						func(&(*el.obj));
				}
				for (const auto& child : node.children)
				{
					if (region->contains(child.triangle))
						processAll(child, func);
					else if (region->intersects(child.triangle))
						processContainedRegions(child, region, func);
				}
			}

			//! Process all the objects intersecting the given region using the passed function object.
			template<class FuncObject> void processAll(const Node& node, FuncObject& func) const
			{
				for (const auto& el : node.elements)
					func(&(*el.obj));
				for (const auto& child : node.children)
					processAll(child, func);
			}

			//! The maximum number of objects per node.
			int maxObjectsPerNode;
			//! The maximum level of the grid. Prevents grid split into too small triangles if unnecessary.
			int maxLevel;
	};

	//! The maximum allowed number of object per node.
	int maxObjectsPerNode;

	RootNode* rootNode;
};

#endif // STELSPHERICALINDEX_HPP


