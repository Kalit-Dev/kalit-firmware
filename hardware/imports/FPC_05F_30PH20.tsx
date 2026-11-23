import type { ChipProps } from "@tscircuit/props"

const pinLabels = {
  pin1: ["pin1"],
  pin2: ["pin2"],
  pin3: ["pin3"],
  pin4: ["pin4"],
  pin5: ["pin5"],
  pin6: ["pin6"],
  pin7: ["pin7"],
  pin8: ["pin8"],
  pin9: ["pin9"],
  pin10: ["pin10"],
  pin11: ["pin11"],
  pin12: ["pin12"],
  pin13: ["pin13"],
  pin14: ["pin14"],
  pin15: ["pin15"],
  pin16: ["pin16"],
  pin17: ["pin17"],
  pin18: ["pin18"],
  pin19: ["pin19"],
  pin20: ["pin20"],
  pin21: ["pin21"],
  pin22: ["pin22"],
  pin23: ["pin23"],
  pin24: ["pin24"],
  pin25: ["pin25"],
  pin26: ["pin26"],
  pin27: ["pin27"],
  pin28: ["pin28"],
  pin29: ["pin29"],
  pin30: ["pin30"],
  pin31: ["pin31"],
  pin32: ["pin32"]
} as const

export const FPC_05F_30PH20 = (props: ChipProps<typeof pinLabels>) => {
  return (
    <chip
      pinLabels={pinLabels}
      supplierPartNumbers={{
  "jlcpcb": [
    "C2856808"
  ]
}}
      manufacturerPartNumber="FPC-05F-30PH20"
      footprint={<footprint>
        <smtpad portHints={["pin31"]} pcbX="8.9398475mm" pcbY="-1.2250293mm" width="1.999996mm" height="2.499995mm" shape="rect" />
<smtpad portHints={["pin32"]} pcbX="-8.9398475mm" pcbY="-1.2250293mm" width="1.999996mm" height="2.499995mm" shape="rect" />
<smtpad portHints={["pin30"]} pcbX="7.2499855mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin29"]} pcbX="6.7501135mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin28"]} pcbX="6.2499875mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin27"]} pcbX="5.7501155mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin26"]} pcbX="5.2499895mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin25"]} pcbX="4.7501175mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin24"]} pcbX="4.2499915mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin23"]} pcbX="3.7501195mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin22"]} pcbX="3.2499935mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin21"]} pcbX="2.7501215mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin20"]} pcbX="2.2499955mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin19"]} pcbX="1.7501235mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin18"]} pcbX="1.2499975mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin17"]} pcbX="0.7501255mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin16"]} pcbX="0.2499995mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin15"]} pcbX="-0.2498725mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin14"]} pcbX="-0.7499985mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin13"]} pcbX="-1.2498705mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin12"]} pcbX="-1.7499965mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin11"]} pcbX="-2.2498685mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin10"]} pcbX="-2.7499945mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin9"]} pcbX="-3.2498665mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin8"]} pcbX="-3.7499925mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin7"]} pcbX="-4.2498645mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin6"]} pcbX="-4.7499905mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin5"]} pcbX="-5.2498625mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin4"]} pcbX="-5.7499885mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin3"]} pcbX="-6.2498605mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin2"]} pcbX="-6.7499865mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<smtpad portHints={["pin1"]} pcbX="-7.2498585mm" pcbY="1.8500217mm" width="0.2999994mm" height="1.2500102mm" shape="rect" />
<silkscreenpath route={[{"x":9.699993300000074,"y":0.25612089999992804},{"x":9.699993300000074,"y":1.2624942999999575},{"x":7.631163300000139,"y":1.2624942999999575}]} />
<silkscreenpath route={[{"x":8.699995299999955,"y":-3.1875095000001465},{"x":9.699993300000074,"y":-3.1875095000001465},{"x":9.699993300000074,"y":-2.7061795000000757}]} />
<silkscreenpath route={[{"x":-9.248076499999911,"y":-3.1875095000001465},{"x":-9.248076499999911,"y":-3.8374955000000455},{"x":9.299994100000049,"y":-3.8374955000000455},{"x":9.299994100000049,"y":-3.237496700000065}]} />
<silkscreenpath route={[{"x":-9.699967899999933,"y":-2.7061795000000757},{"x":-9.699967899999933,"y":-3.1875095000001465},{"x":-8.649957299999869,"y":-3.1875095000001465}]} />
<silkscreenpath route={[{"x":-7.631137899999885,"y":1.2624942999999575},{"x":-9.699967899999933,"y":1.2624942999999575},{"x":-9.699967899999933,"y":0.25612089999992804}]} />
<silkscreencircle pcbX="-7.8269465mm" pcbY="1.7134967mm" radius="0.127mm" />
<silkscreentext text="{NAME}" pcbX="-0.0070485mm" pcbY="3.4694007mm" anchorAlignment="center" fontSize="1mm" />
<courtyardoutline outline={[{"x":-10.189845499999933,"y":2.7250267999999096},{"x":10.189845500000047,"y":2.7250267999999096},{"x":10.189845500000047,"y":-4.0924993000000995},{"x":-10.189845499999933,"y":-4.0924993000000995},{"x":-10.189845499999933,"y":2.7250267999999096}]} />
      </footprint>}
      cadModel={{
        objUrl: "https://modelcdn.tscircuit.com/easyeda_models/assets/C2856808.obj?uuid=33c84ec70d7e4ec4a1b50d4c30dfabe5",
        stepUrl: "https://modelcdn.tscircuit.com/easyeda_models/assets/C2856808.step?uuid=33c84ec70d7e4ec4a1b50d4c30dfabe5",
        pcbRotationOffset: 0,
        modelOriginPosition: { x: -0.000038099999983387534, y: -1.1874990999999229, z: 0 },
      }}
      {...props}
    />
  )
}