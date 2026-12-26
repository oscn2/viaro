// Decides what of OSM is drawn: tags in, map layer + properties + zoom range out.
#pragma once
#include "pbf.h"
namespace viaro {

enum class Layer : uint8_t { Landcover, Landuse, Water, Waterway, Boundary, Aeroway, Road, Rail, Building, Peak, Poi, HouseNumber, Place, Land, Ocean, Count };
extern char const* const kLayerNames[size_t(Layer::Count)];

enum class Key : uint8_t { Class, Name, Ref, Tunnel, Bridge, Oneway, Ramp, Height, MinHeight, Level, Rank, Ele, Number, Pop, NameDe, Count };
extern char const* const kKeyNames[size_t(Key::Count)];

struct Prop { Key key; bool isInt; int64_t num; std::string str; int minZoom; };  // left out below minZoom

struct Feature {
  Layer layer; int minZoom, maxZoom = 14; int64_t rank = 0;
  std::vector<Prop> props;
  Feature(Layer l, int z) : layer(l), minZoom(z) {}
  Feature& add(Key k, std::string_view v, int z = 0) { if (!v.empty()) props.push_back({k, false, 0, std::string(v), z}); return *this; }
  Feature& add(Key k, int64_t v, int z = 0) { props.push_back({k, true, v, {}, z}); return *this; }
};

void nodeFeatures(pbf::Tags const& t, std::vector<Feature>& out);
void lineFeatures(pbf::Tags const& t, bool closed, std::vector<Feature>& out);
void areaFeatures(pbf::Tags const& t, std::vector<Feature>& out);       // filled shapes
void areaLabelFeatures(pbf::Tags const& t, std::vector<Feature>& out);  // point in the middle of an area
// Class of a point of interest ("fuel", "station", ...) and its importance, or empty.
std::string_view poiClass(pbf::Tags const& t, int* rank = nullptr);
bool isArea(pbf::Tags const& t);                                        // closed way that is a surface
bool interesting(pbf::Tags const& t);                                   // cheap pre-check
Feature boundaryFeature(int adminLevel);
double parseMetres(std::string_view v, double fallback);
}  // namespace viaro
