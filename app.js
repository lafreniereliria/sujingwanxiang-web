const WORKBENCH_DATA = {
  data: {
    kicker: "01 / DATA ASSET & GOVERNANCE ENGINE",
    title: "科研数据资产管理与结构化检索平台",
    desc: "围绕科研数据的采集、整理、入库与多维查询搭建定制化管理工具，把分散在 Excel/CSV 与实验仪器中的记录转化为结构化、可追溯的数据资产。",
    scenarios: [
      "多批次实验数据表的统一登记、版本归档与权限维护",
      "严格 Schema 字段校验、多条件组合检索与子集批量导出",
      "实验记录、样本批次、传感器/图像附件的关联血缘管理"
    ],
    deliverables: [
      "定制化数据模型与 ER 字段关系契约设计",
      "响应式 Web 数据管理后台与秒级条件检索台",
      "CSV/Parquet/Excel 导出、自动备份脚本与操作手册"
    ],
    consoleLines: [
      { k: "schema_validation", v: "PASSED · 48 fields verified", ok: true },
      { k: "sample_lineage_index", v: "128,400 records indexed (14ms)", ok: true },
      { k: "export_pipeline", v: "CSV / JSON / Parquet Ready", ok: true }
    ],
    stack: ["PostgreSQL / SQLite", "FastAPI / Go", "React / TypeScript", "Schema Validator"],
    consultType: "高校科研项目 - 数据管理"
  },
  viz: {
    kicker: "02 / SCIENTIFIC VISUALIZATION & ANALYTICS",
    title: "科研指标看板与论文级交互式分析视图",
    desc: "将多来源的实验数据、消融实验指标与统计分布整理为高信息密度可视化面板，支持按实验周期与对照组别动态切分，赋能课题汇报与论文图表输出。",
    scenarios: [
      "多批次实验指标、训练曲线与误差带的多维趋势对比",
      "论文级统计图表、热力分布与高维特征投影交互展示",
      "课题组内部共用的实时实验看板与项目结题汇报演示台"
    ],
    deliverables: [
      "针对学科场景定制的图表类型与多维交互筛选方案",
      "支持大屏汇报与桌面浏览的响应式数据看板系统",
      "动态数据更新接口、SVG/PDF 矢量导出与使用说明"
    ],
    consoleLines: [
      { k: "cohort_comparison", v: "Batch A vs Batch B (p < 0.004)", ok: true },
      { k: "render_engine", v: "WebGL / Canvas2D 60fps @ 50k pts", ok: true },
      { k: "vector_export", v: "Publication-ready SVG / PDF", ok: true }
    ],
    stack: ["ECharts / D3.js", "WebGL / Plotly", "Next.js / Vue3", "Python Pandas"],
    consultType: "高校科研项目 - 可视化看板"
  },
  sim: {
    kicker: "03 / NUMERICAL & PHYSICAL SIMULATION STUDIO",
    title: "模型参数配置、批量计算与仿真结果工作台",
    desc: "面向科研与工程计算场景，把分散的命令行脚本、网格/超参配置、异步计算任务与物理场截面/结果云图整合进同一个现代化工作界面。",
    scenarios: [
      "模型参数可视化配置、参数网格扫描与批量计算任务调度",
      "物理场截面、等值线、时序演化与结果云图交互式查看",
      "多组参数计算结果的同屏并排对照、残差分析与报告生成"
    ],
    deliverables: [
      "前处理参数校验器、网格/边界条件配置界面",
      "Python / C++ / MATLAB 计算内核封装与任务进度监控台",
      "多组仿真结果对比视图、截面切片工具与导出说明"
    ],
    consoleLines: [
      { k: "solver_kernel_bridge", v: "Python / C++ Worker Pool Active", ok: true },
      { k: "parametric_sweep", v: "16 Parameter Groups · Completed", ok: true },
      { k: "field_contour_slice", v: "2D/3D Mesh Cross-Section Ready", ok: true }
    ],
    stack: ["Python / NumPy / SciPy", "C++ / MATLAB Bridge", "Task Queue", "WebGL Contour"],
    consultType: "高校科研项目 - 模型仿真"
  },
  integration: {
    kicker: "04 / END-TO-END SYSTEM INTEGRATION",
    title: "实验设备、算法管线与多系统全链路集成",
    desc: "梳理实验室仪器导出、样本数据库、算法推理脚本与业务展示端之间的数据流转关系，完成接口联调与自动化编排，消除人工搬运与重复录入。",
    scenarios: [
      "实验设备导出数据与实验室样本管理系统的自动解析对接",
      "多分析工具、评测脚本与数据库之间的数据同步流水线",
      "课题组既有旧系统功能重构、权限统一与门户整合"
    ],
    deliverables: [
      "跨系统数据流架构图与标准化 API 接口契约文档",
      "全链路数据转换、异常重试与系统对接开发联调",
      "Docker 容器化/内网服务器一键部署与运维交接文档"
    ],
    consoleLines: [
      { k: "device_ingest_adapter", v: "Auto-syncing Lab Instrument Logs", ok: true },
      { k: "api_gateway_health", v: "99.98% Uptime · Zero Manual Copy", ok: true },
      { k: "delivery_package", v: "Docker Compose + Source Code", ok: true }
    ],
    stack: ["REST / WebSocket API", "Docker / Linux", "ETL Pipeline", "Auth & RBAC"],
    consultType: "高校科研项目 - 系统集成"
  }
};

function selectWorkbenchTab(key) {
  const data = WORKBENCH_DATA[key];
  if (!data) return;

  document.querySelectorAll('.service-tab-btn').forEach(btn => {
    btn.classList.toggle('active', btn.dataset.tab === key);
  });

  document.getElementById('wb-kicker').textContent = data.kicker;
  document.getElementById('wb-title').textContent = data.title;
  document.getElementById('wb-desc').textContent = data.desc;

  const scenEl = document.getElementById('wb-scenarios');
  scenEl.innerHTML = data.scenarios.map(s => `<li>${s}</li>`).join('');

  const delivEl = document.getElementById('wb-deliverables');
  delivEl.innerHTML = data.deliverables.map(d => `<li>${d}</li>`).join('');

  const conEl = document.getElementById('wb-console');
  conEl.innerHTML = data.consoleLines
    .map(line => `<div class="console-line"><span>$ ${line.k}</span><span class="console-ok">${line.v}</span></div>`)
    .join('');

  const stackEl = document.getElementById('wb-stack');
  stackEl.innerHTML = data.stack.map(t => `<span class="stack-pill">${t}</span>`).join('');

  const consultBtn = document.getElementById('wb-consult-btn');
  if (consultBtn) {
    consultBtn.onclick = () => prefillConsultation(data.consultType);
  }
}

function filterCases(category) {
  document.querySelectorAll('.filter-chip').forEach(chip => {
    chip.classList.toggle('active', chip.dataset.filter === category);
  });

  document.querySelectorAll('.case-card').forEach(card => {
    const match = category === 'all' || card.dataset.category === category;
    card.style.display = match ? 'flex' : 'none';
  });
}

function prefillConsultation(typeLabel) {
  const select = document.getElementById('req-type');
  const desc = document.getElementById('req-desc');
  if (select) {
    if (typeLabel.includes('个人')) {
      select.value = '个人软件开发';
    } else if (typeLabel.includes('软著')) {
      select.value = '软著申请';
    } else if (typeLabel.includes('鉴定')) {
      select.value = '软件第三方鉴定';
    } else if (typeLabel.includes('转化')) {
      select.value = '成果转化';
    } else {
      select.value = '高校科研项目';
    }
  }
  if (desc && !desc.value.trim()) {
    desc.value = `【咨询方向：${typeLabel}】\n1. 需求背景与场景：\n2. 期望核心功能：\n3. 期望交付时间：`;
  }
  const contactEl = document.getElementById('contact');
  if (contactEl) {
    contactEl.scrollIntoView({ behavior: 'smooth' });
  }
}

function showToast(message) {
  const toast = document.getElementById('site-toast');
  if (!toast) return;
  toast.textContent = message;
  toast.classList.add('show');
  clearTimeout(window.__toastTimer);
  window.__toastTimer = setTimeout(() => {
    toast.classList.remove('show');
  }, 2800);
}

function copyText(text, label) {
  if (navigator.clipboard && navigator.clipboard.writeText) {
    navigator.clipboard.writeText(text).then(() => {
      showToast(`已复制${label}：${text}`);
    }).catch(() => {
      fallbackCopy(text, label);
    });
  } else {
    fallbackCopy(text, label);
  }
}

function fallbackCopy(text, label) {
  const ta = document.createElement('textarea');
  ta.value = text;
  document.body.appendChild(ta);
  ta.select();
  document.execCommand('copy');
  document.body.removeChild(ta);
  showToast(`已复制${label}`);
}

function handleBriefSubmit(e) {
  e.preventDefault();
  const name = document.getElementById('req-name').value.trim();
  const contact = document.getElementById('req-contact').value.trim();
  const org = document.getElementById('req-org').value.trim() || '未填写';
  const type = document.getElementById('req-type').value;
  const budget = document.getElementById('req-budget').value;
  const desc = document.getElementById('req-desc').value.trim();

  if (!name || !contact || !type || !desc) {
    showToast('请先填写完整带 * 的必填项');
    return;
  }

  const summary = [
    `【溯鲸万象 · 项目需求咨询单】`,
    `姓名/称呼：${name}`,
    `联系方式：${contact}`,
    `学校/单位：${org}`,
    `需求类型：${type}`,
    `预算范围：${budget}`,
    `需求描述：`,
    desc
  ].join('\n');

  const pre = document.getElementById('brief-output-pre');
  const box = document.getElementById('brief-result-box');
  const mailtoBtn = document.getElementById('brief-mailto-link');

  pre.textContent = summary;
  box.classList.add('visible');

  const subject = encodeURIComponent(`【项目咨询】${type} - ${name} (${org})`);
  const body = encodeURIComponent(summary);
  mailtoBtn.href = `mailto:hello@sujingwanxiang.com?subject=${subject}&body=${body}`;

  copyText(summary, '结构化需求简报');
}

let currentLang = 'zh';
function toggleLanguage() {
  currentLang = currentLang === 'zh' ? 'en' : 'zh';
  const btn = document.getElementById('lang-toggle-btn');
  btn.textContent = currentLang === 'zh' ? 'EN / 中文' : '中文 / EN';

  document.querySelectorAll('[data-en]').forEach(el => {
    if (!el.dataset.zh) {
      el.dataset.zh = el.innerHTML;
    }
    el.innerHTML = currentLang === 'en' ? el.dataset.en : el.dataset.zh;
  });

  showToast(currentLang === 'en' ? 'Switched to English overview' : '已切换为中文界面');
}

document.addEventListener('DOMContentLoaded', () => {
  selectWorkbenchTab('data');

  document.querySelectorAll('.service-tab-btn').forEach(btn => {
    btn.addEventListener('click', () => selectWorkbenchTab(btn.dataset.tab));
  });

  document.querySelectorAll('.filter-chip').forEach(chip => {
    chip.addEventListener('click', () => filterCases(chip.dataset.filter));
  });

  const form = document.getElementById('project-brief-form');
  if (form) {
    form.addEventListener('submit', handleBriefSubmit);
  }
});
