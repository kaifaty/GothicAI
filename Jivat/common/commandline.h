#pragma once

#include <Tempest/Platform>
#include <Tempest/Dir>

#include <cstdint>
#include <stdexcept>
#include <string>

#include "engineconstants.h"

class GothicNotFoundException : std::logic_error {
  using logic_error::logic_error;
  };

class CommandLine {
  public:
    CommandLine(int argc,const char** argv);
    ~CommandLine();
    CommandLine(const CommandLine&)            = delete;
    CommandLine& operator=(const CommandLine&) = delete;
    CommandLine(CommandLine&&)                 = delete;
    CommandLine& operator=(CommandLine&&)      = delete;
    static const CommandLine& inst();
    static bool hasInstance() noexcept;
    static bool renderPipelineEnabled();

    enum GraphicBackend : uint8_t {
      Vulkan,
      DirectX12
      };
    auto                graphicsApi() const -> GraphicBackend;
    std::u16string_view rootPath() const;
    std::u16string_view modPath() const { return gmod; }
    std::u16string      nestedPath(const std::initializer_list<const char16_t*> &name, Tempest::Dir::FileType type) const;

    bool                isDevMode()        const { return devmode;      }
    bool                isValidationMode() const { return isDebug;      }
    bool                isWindowMode()     const { return isWindow;     }
    // -rt 0|1 and JIVAT_RT=0|1, each -1 when not given: Shaders::setupOptions decides with RayTracingRule
    int                 rayTracingArg()    const { return rtArg;        }
    int                 rayTracingEnv()    const { return rtEnv;        }
    GiMethod            isRtGi()           const { return isGi;         }
    bool                hasRtGiArg()       const { return isGiSet;      }
    bool                isMeshShading()    const { return isMeshSh;     }
    bool                isBindless()       const { return isBindlessSh; }
    bool                isVirtualShadow()  const { return isVsm;        }
    bool                doStartMenu()      const { return !noMenu;      }
    bool                doIntro()          const { return !noIntro;     }
    bool                doHeroHead()       const { return !noHeroHead;  }
    bool                doRenderRig()      const { return !noRenderRig; }
    bool                doHandMotion()     const { return !noHandMotion; }
    Benchmark           isBenchmarkMode()  const { return isBenchmark;  }
    uint32_t            aaPreset()         const { return aaPresetId;   }
    bool                doTaa()            const { return isTaa;        }
    bool                doEye()            const { return isEye;        }
    int                 motionVectors()    const { return isMv;         }
    bool                doHashedAlpha()    const { return isHashAlpha;  }
    std::string_view    defaultSave()      const { return saveDef;    }
    std::string_view    modsDir()          const { return modsPath;   }
    std::string_view    standaloneGame()   const { return gameSpec;   }
    std::string_view    engineCoreDir()    const { return engineCore; }
    std::string_view    aiGamedataDir()    const { return aiGamedataPath; }
    bool                isStandaloneGame() const { return !gameSpec.empty(); }

    std::string         wrldDef;

  private:
    CommandLine*        prevInstance = nullptr;
    CommandLine*        nextInstance = nullptr;
    GraphicBackend      graphics = GraphicBackend::Vulkan;
    std::u16string      gpath, gmod;
    std::string         saveDef;
    std::string         modsPath;
    std::string         gameSpec;
    std::string         engineCore;
    std::string         aiGamedataPath;
    bool                devmode      = false;
    bool                noMenu       = false;
    bool                noIntro      = false;  // -nointro: no videos, the start's dialog counts as told
    bool                noHeroHead   = false;
    bool                noRenderRig  = false;  // --no-render-rig: bodies on Gothic's skeleton (graphics/mesh/renderrig)
    bool                noHandMotion = false;  // --no-hand-motion: no UDP receiver of hand motion (input/handmotion)
    Benchmark           isBenchmark  = Benchmark::None;
    bool                isWindow     = false;
    bool                isDebug      = false;
    // ray tracing: -rt 0|1, then JIVAT_RT=0|1, then [INTERNAL] rayTracing in Gothic.ini, else the rule of
    // graphics/raytracingrule.h — on for a discrete NVIDIA RTX on Vulkan (2026-11-14), off elsewhere, the Mac too
    int                 rtArg        = -1;
    int                 rtEnv        = -1;
#if defined(__OSX__)
    bool                isMeshSh     = false;  // slower on M1 (reports/render-features/2026-10-18)
#else
    bool                isMeshSh     = true;
#endif
    bool                isBindlessSh = true;
#if defined(__APPLE__)
    // virtual shadow maps: off on Metal (M1 Pro: +6.5..21 ms GPU at 2560x1440 without the static cache), -vsm 1 enables
    bool                isVsm        = false;
#else
    bool                isVsm        = true;  // virtual shadow maps: sun and lamp shadows, where the GPU can (Shaders::isVsmSupported)
#endif
    GiMethod            isGi         = GiMethod::None;
    bool                isGiSet      = false;  // -gi given: else Gothic picks by the device
    uint32_t            aaPresetId = 1;        // CMAA2; -aa 0 turns it off
    bool                isTaa      = true;     // temporal AA (replaces CMAA2); -taa 0 turns it off
    bool                isEye      = true;     // the eye's adaptation under -gi 1 (graphics/eyeadaptation.h); -eye 0 turns it off
    int                 isMv       = -1;       // motion vectors of objects: -mv 0|1; -1 unset, the ini decides
    bool                isHashAlpha = true;    // hashed alpha of our glTF MASK under TAA (BK_HASHED_ALPHA); -hashalpha 0: threshold 0.5
  };

