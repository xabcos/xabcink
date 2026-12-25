import CoreImage
import Foundation
let scanner = CIDetector(ofType:CIDetectorTypeQRCode,context:nil,options:[CIDetectorAccuracy:CIDetectorAccuracyHigh])!
for (file,expected) in [("join","WIFI:T:nopass;S:XABC-6B5C25;;"),("browse","http://192.168.4.1/")] {
    let input=CIImage(contentsOf:URL(fileURLWithPath:"out/"+file+".png"))!
    let messages=scanner.features(in:input).compactMap{($0 as? CIQRCodeFeature)?.messageString}
    guard messages == [expected] else {print(file,"QR decode failed");exit(1)}
    print(file,"screen QR decoded correctly")
}
