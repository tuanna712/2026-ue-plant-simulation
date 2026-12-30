# Third-party notices

## UR5e meshes and kinematics

`greenhouse-sim/Content/GreenhouseSim/Robot/Meshes/SM_UR5e_*` are converted from the visual meshes of
[Universal_Robots_ROS2_Description](https://github.com/UniversalRobots/Universal_Robots_ROS2_Description)
(Universal Robots and contributors), commit `d2d53bb3dd80ff343852c01464474fd2aee18453`, by
`greenhouse-edge/tools/make_robot_meshes.py`. Its UR5e kinematic values are copied into that tool and into
`greenhouse-sim/Source/GreenhouseSim/Private/UrArm.cpp`. Licence (BSD-3-Clause), as distributed with it:

```
Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

   * Redistributions of source code must retain the above copyright
     notice, this list of conditions and the following disclaimer.

   * Redistributions in binary form must reproduce the above copyright
     notice, this list of conditions and the following disclaimer in the
     documentation and/or other materials provided with the distribution.

   * Neither the name of the copyright holder nor the names of its
     contributors may be used to endorse or promote products derived from
     this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
```

## libzmq

`greenhouse-sim/Plugins/SimBridge/Source/ThirdParty/zmq/` holds [libzmq](https://github.com/zeromq/libzmq) 4.3.5
(the ZeroMQ authors): its `zmq.h` and static libraries built from the unmodified release by `build_mac.sh`,
`build_windows.ps1` and `build_linux.sh`. Licence: Mozilla Public License 2.0, full text in `LICENSE` in that folder.
Source: https://github.com/zeromq/libzmq/releases/tag/v4.3.5
