(function(){"use strict";let e;self.onmessage=t=>{e!==void 0&&(clearTimeout(e),e=void 0);const s=t.data;s>=0&&(e=setTimeout(()=>{e=void 0,self.postMessage(0)},s))}})();
