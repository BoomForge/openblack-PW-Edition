#include "Camera/PWCapture.h"
#include "Camera/PWCameraMotion.h"
#include <cassert>
int main(){
    auto down=openblack::camera::PWForwardComponents(-2,0.7f);
    assert(down[0]<0&&down[1]<0&&std::abs(std::hypot(down[0],down[1])-2)<0.0001f);
    assert(openblack::camera::PWForwardComponents(-1,-0.5f)[1]>0);
    std::vector<pw::CaptureKey> keys{{{0,20,0},{0,10,10}},{{10,30,10},{10,20,20}},{{20,40,20},{20,30,30}}};
    assert(pw::ValidCapturePath(keys,5,30));
    assert(pw::SampleCapturePath(keys,0,5,true).eye==keys[0].eye);
    assert(pw::SampleCapturePath(keys,5,5,true).eye==keys[1].eye);
    assert(pw::SampleCapturePath(keys,10,5,true).eye==keys[2].eye);
    assert(pw::CaptureFrames(3,5,30)==301);
    auto path=pw::UniqueCapture(std::filesystem::temp_directory_path(),"pw-camera-test-",".pwcam");
    std::string status;assert(pw::SaveCapturePath(path,keys,5,30,true,status));
    assert(!pw::SaveCapturePath(path,keys,5,30,true,status));
    std::vector<pw::CaptureKey> loaded;float segment;int fps;bool smooth;
    assert(pw::LoadCapturePath(path,loaded,segment,fps,smooth,status)&&loaded[1].eye==keys[1].eye&&segment==5&&fps==30&&smooth);
    std::filesystem::remove(path);
    keys[1].focus=keys[1].eye;assert(!pw::ValidCapturePath(keys,5,30));
}
