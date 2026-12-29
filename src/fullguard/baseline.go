package main

import (
	"errors"
	"zizai/internal/engine"
)

// Generate directly from the typed keys. Only the per-character reading
// constraints accompany the prompt. No PY candidates enter the model.
func (m *modelWorker) generate(q query) (inference, error) {
	q.Candidates = nil
	q.Readings = engine.ReadingGraph(q.Pinyin)
	if len(q.Readings) == 0 {
		return inference{}, errors.New("无效拼音")
	}
	out, err := m.score(q)
	if err != nil {
		return out, err
	}
	if !out.Result.Generated {
		return inference{}, errors.New("推理程序不支持拼音生成，请同步更新核心")
	}
	return out, nil
}
