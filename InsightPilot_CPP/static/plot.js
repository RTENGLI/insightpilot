document.getElementById('go').onclick=async()=>{
 const file=document.getElementById('file').files[0];
 const q=document.getElementById('q').value.trim();
 if(!file){alert('Select a CSV file');return;}
 const text=await file.text();
 const res=await fetch('/analyze',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({question:q,csvData:text})});
 const data=await res.json();
 document.getElementById('summary').textContent=data.summary||'(no summary)';
 if(data.chart&&data.chart.data){Plotly.newPlot('chart',data.chart.data,data.chart.layout||{});}else{document.getElementById('chart').innerHTML='<em>No chart</em>';}
};