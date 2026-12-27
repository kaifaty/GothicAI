#pragma once

#include <cstddef>
#include <vector>

class WayPoint;
class Serialize;

class WayPath final {
  public:
    WayPath();

    void load(Serialize& fin);
    void save(Serialize& fout);

    void add(const WayPoint& p){ dat.push_back(&p); }
    void reserve(size_t n);
    void clear();
    void reverse();

    const WayPoint* pop();
    const WayPoint* first() const;
    const WayPoint* last()  const;

  private:
    friend struct WayMatrixContract;
    std::vector<const WayPoint*> dat;
  };
