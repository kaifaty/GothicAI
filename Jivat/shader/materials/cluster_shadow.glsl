#ifndef CLUSTER_SHADOW_GLSL
#define CLUSTER_SHADOW_GLSL

layout(binding = L_ClusterShadowIndex, std430) readonly buffer ClusterShadowIndices { uint          clusterShadowIndex[]; };
layout(binding = L_ClusterShadow,      std430) readonly buffer ClusterShadows       { ShadowCluster clusterShadows[];     };

ShadowCluster shadowClusterRecord(uint clusterId) {
  if(clusterId >= clusterShadowIndex.length())
    return ShadowCluster(0u, 0, 0u, 0u);
  const uint index = clusterShadowIndex[clusterId];
  if(index == 0u)
    return ShadowCluster(0u, 0, 0u, 0u);
  return clusterShadows[index - 1u];
  }

Cluster shadowCluster(uint clusterId, Cluster cluster) {
  return applyShadowCluster(cluster, shadowClusterRecord(clusterId));
  }

#endif
