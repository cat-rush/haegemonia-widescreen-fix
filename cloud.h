#pragma once
/* D3D8 and D3D9 headers must live in separate translation units. */
struct CloudState;
HRESULT cloud_begin(IUnknown *wrapper, const float *center, struct CloudState **state);
HRESULT cloud_restore(struct CloudState *state);
void cloud_reset(void);
